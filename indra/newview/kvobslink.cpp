/**
 * @file kvobslink.cpp
 * @brief See kvobslink.h
 *
 * Copyright (c) 2026 Kirstenlee Cinquetti (Lee Quick)
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in all
 * copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
 * SOFTWARE.
 */

#include "llviewerprecompiledheaders.h"

#include "kvobslink.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

#include <boost/json.hpp>
#include <websocketpp/config/boost_config.hpp>
#include <websocketpp/config/asio_no_tls_client.hpp>
#include <websocketpp/client.hpp>

#include <windows.h>
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")

namespace
{
    typedef websocketpp::client<websocketpp::config::asio_client> Client;
    namespace json = boost::json;

    constexpr int OUTPUTS_EVENTS = 1 << 6;          // the only events asked for
    constexpr int AUTHENTICATION_FAILED = 4009;

    // base64 of the SHA-256 of the text, the step obs-websocket's sign-in is made of
    std::string digest(const std::string& text)
    {
        unsigned char hash[32] = {};
        if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, (PUCHAR)text.data(), (ULONG)text.size(), hash, sizeof(hash)) != 0)
        {
            return std::string();
        }
        static const char* const kAlphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string out;
        for (int i = 0; i < 32; i += 3)
        {
            const int bytes = 32 - i < 3 ? 32 - i : 3;
            unsigned v = 0;
            for (int k = 0; k < 3; ++k) { v = (v << 8) | (k < bytes ? hash[i + k] : 0); }
            for (int k = 0; k < 4; ++k) { out += k <= bytes ? kAlphabet[(v >> (18 - 6 * k)) & 63] : '='; }
        }
        return out;
    }

    std::string text(const json::object& o, const char* key)
    {
        const json::value* v = o.if_contains(key);
        return v && v->is_string() ? std::string(v->get_string().c_str()) : std::string();
    }

    const json::object* child(const json::object& o, const char* key)
    {
        const json::value* v = o.if_contains(key);
        return v ? v->if_object() : nullptr;
    }
}

struct KVObsLink::Impl
{
    std::thread thread;
    mutable std::mutex mutex;           // client, handle, events and the quit flag's wait
    std::condition_variable wake;
    std::atomic<EState> state{ OFF };
    std::atomic<bool> recording{ false };
    bool quit = false;
    Client* client = nullptr;           // the running one, or null between attempts
    websocketpp::connection_hdl handle;
    std::vector<Event> events;
    int port = 0;
    std::string password;

    void send(const json::object& message)
    {
        std::lock_guard<std::mutex> lock(mutex);
        if (!client) { return; }
        websocketpp::lib::error_code ec;
        client->send(handle, json::serialize(message), websocketpp::frame::opcode::text, ec);
    }

    void request(const char* type)
    {
        send({ { "op", 6 }, { "d", json::object{ { "requestType", type }, { "requestId", type } } } });
    }

    void note(bool now, const std::string& path)
    {
        if (recording.exchange(now) == now) { return; }
        std::lock_guard<std::mutex> lock(mutex);
        events.push_back({ now, path });
    }

    void receive(const std::string& payload)
    {
        boost::system::error_code ec;
        const json::value parsed = json::parse(payload, ec);
        if (ec || !parsed.is_object()) { return; }
        const json::object& message = parsed.get_object();
        const json::value* op = message.if_contains("op");
        const json::object* d = child(message, "d");
        if (!op || !op->is_int64() || !d) { return; }

        switch (op->get_int64())
        {
        case 0:     // hello: identify, signing the challenge if there is one
        {
            json::object identify{ { "rpcVersion", 1 }, { "eventSubscriptions", OUTPUTS_EVENTS } };
            if (const json::object* auth = child(*d, "authentication"))
            {
                identify["authentication"] = digest(digest(password + text(*auth, "salt")) + text(*auth, "challenge"));
            }
            send({ { "op", 1 }, { "d", identify } });
            break;
        }
        case 2:     // identified
            state = CONNECTED;
            request("GetRecordStatus");
            break;
        case 5:     // event
        {
            const json::object* data = child(*d, "eventData");
            if (text(*d, "eventType") != "RecordStateChanged" || !data) { break; }
            const std::string now = text(*data, "outputState");
            if (now == "OBS_WEBSOCKET_OUTPUT_STARTED") { note(true, std::string()); }
            else if (now == "OBS_WEBSOCKET_OUTPUT_STOPPED") { note(false, text(*data, "outputPath")); }
            break;
        }
        case 7:     // answer
        {
            const json::object* data = child(*d, "responseData");
            if (text(*d, "requestType") == "GetRecordStatus" && data)
            {   // already recording when we arrived: remembered, but not reported as a new take
                const json::value* active = data->if_contains("outputActive");
                recording = active && active->is_bool() && active->get_bool();
            }
            break;
        }
        default:
            break;
        }
    }

    // one connection, from dialling to closing
    void session()
    {
        Client ws;
        ws.clear_access_channels(websocketpp::log::alevel::all);
        ws.clear_error_channels(websocketpp::log::elevel::all);
        websocketpp::lib::error_code ec;
        ws.init_asio(ec);
        if (ec) { return; }
        ws.set_open_handshake_timeout(3000);
        ws.set_message_handler([this](websocketpp::connection_hdl, Client::message_ptr m) { receive(m->get_payload()); });
        ws.set_close_handler([this, &ws](websocketpp::connection_hdl h)
        {
            websocketpp::lib::error_code error;
            Client::connection_ptr connection = ws.get_con_from_hdl(h, error);
            if (!error && connection->get_remote_close_code() == AUTHENTICATION_FAILED) { state = REFUSED; }
        });

        Client::connection_ptr connection = ws.get_connection("ws://127.0.0.1:" + std::to_string(port), ec);
        if (ec) { return; }
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (quit) { return; }
            client = &ws;
            handle = connection->get_handle();
        }
        ws.connect(connection);
        ws.run();

        std::lock_guard<std::mutex> lock(mutex);
        client = nullptr;
    }

    void run()
    {
        while (true)
        {
            state = SEARCHING;
            try
            {
                session();
            }
            catch (const std::exception&)
            {
            }
            recording = false;
            if (state == REFUSED) { return; }
            state = SEARCHING;
            std::unique_lock<std::mutex> lock(mutex);
            if (wake.wait_for(lock, std::chrono::seconds(3), [this] { return quit; })) { return; }
        }
    }
};

KVObsLink::KVObsLink() : mImpl(std::make_unique<Impl>()) {}

KVObsLink::~KVObsLink() { stop(); }

void KVObsLink::start(int port, const std::string& password)
{
    stop();
    mImpl->port = port;
    mImpl->password = password;
    mImpl->quit = false;
    mImpl->state = SEARCHING;
    mImpl->thread = std::thread([this] { mImpl->run(); });
}

void KVObsLink::stop()
{
    {
        std::lock_guard<std::mutex> lock(mImpl->mutex);
        mImpl->quit = true;
        if (mImpl->client) { mImpl->client->stop(); }
    }
    mImpl->wake.notify_all();
    if (mImpl->thread.joinable()) { mImpl->thread.join(); }
    mImpl->state = OFF;
    mImpl->recording = false;
    mImpl->events.clear();
}

KVObsLink::EState KVObsLink::state() const { return mImpl->state; }

bool KVObsLink::recording() const { return mImpl->recording; }

void KVObsLink::startRecord() { mImpl->request("StartRecord"); }

void KVObsLink::stopRecord() { mImpl->request("StopRecord"); }

std::vector<KVObsLink::Event> KVObsLink::takeEvents()
{
    std::lock_guard<std::mutex> lock(mImpl->mutex);
    std::vector<Event> out;
    out.swap(mImpl->events);
    return out;
}
