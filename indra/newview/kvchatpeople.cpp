/**
 * @file kvchatpeople.cpp
 * @brief S24 Conversations: who is in a conversation, moderation, and the card for one-to-one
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
#include "kvpalette.h"
#include "kvlang.h"

#include "kvchatpeople.h"

#include "DXDraw2D.h"
#include "kvuidraw.h"
#include "krlvhandler.h"
#include "llagent.h"
#include "llavataractions.h"
#include "llavatarnamecache.h"
#include "llcallingcard.h"
#include "llconversationmodel.h"
#include "llconversationview.h"
#include "llfloaterimcontainer.h"
#include "llfloaterimsessiontab.h"
#include "llfolderview.h"
#include "DXFont.h"
#include "llimview.h"
#include "llmutelist.h"
#include "lllocalcliprect.h"
#include "llnearbyvoicemoderation.h"
#include "llnotificationsutil.h"
#include "llparticipantlist.h"
#include "llspeakers.h"
#include "llviewercontrol.h"
#include "llworld.h"
#include "roles_constants.h"

#include <algorithm>

static LLDefaultChildRegistry::Register<KVChatPeople> r_people("kv_chat_people");

namespace
{
    using namespace kvui;

    const LLColor4& kText = kvpalette::tone(kvpalette::T_TEXT);
    const LLColor4& kDim = kvpalette::tone(kvpalette::T_DIM);
    const LLColor4& kMute = kvpalette::tone(kvpalette::T_MUTE);
    const LLColor4& kAmber = kvpalette::tone(kvpalette::T_WARN);
    const LLColor4& kLive = kvpalette::tone(kvpalette::T_GOOD);
    const LLColor4& kBad = kvpalette::tone(kvpalette::T_BAD);
    const kvtheme::Themed kBg(0.016f, 0.027f, 0.047f, 1.f);

    const S32 ROW_H = 26;
    const S32 HEAD_H = 24;

    LLColor4 accentColor(const LLView* view)
    {
        return KVEmojiGround::accent(view);
    }

    void box(const LLRect& rc, const LLColor4& fill)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        dx_rect_2d(rc, fill, true);
    }

    void disc(TextList& text, F32 x, F32 y, F32 radius, const LLUUID& id, const std::string& name, DXFont* font)
    {
        static const LLColor4 kHues[8] = {
            LLColor4(0.16f, 0.36f, 0.42f, 1.f), LLColor4(0.30f, 0.18f, 0.42f, 1.f), LLColor4(0.42f, 0.16f, 0.28f, 1.f),
            LLColor4(0.42f, 0.28f, 0.14f, 1.f), LLColor4(0.24f, 0.40f, 0.16f, 1.f), LLColor4(0.16f, 0.40f, 0.28f, 1.f),
            LLColor4(0.16f, 0.26f, 0.44f, 1.f), LLColor4(0.38f, 0.36f, 0.14f, 1.f) };
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        fillCircle(x, y, radius, kHues[id.mData[0] & 7], 28);

        const LLWString wide = utf8str_to_wstring(name);
        LLWString initials;
        bool start = true;
        for (llwchar c : wide)
        {
            if (c == ' ') { start = true; continue; }
            if (start && (c > 127 || isalnum((int)c)))
            {
                initials += c > 127 ? c : (llwchar)toupper((int)c);
                if (initials.size() == 2) { break; }
            }
            start = false;
        }
        addText(text, wstring_to_utf8str(initials), font, (S32)x, (S32)y,
                kvpalette::light() ? kvpalette::defaultTone(kvpalette::T_TEXT, false) : kText, DXFont::HCENTER, DXFont::VCENTER);
    }

    // how you have blocked someone yourself, if you have
    std::string blockedNote(const LLUUID& id)
    {
        const LLMuteList* mutes = LLMuteList::getInstance();
        if (id == gAgentID || !mutes->isMuted(id)) { return std::string(); }
        const bool text = mutes->isMuted(id, LLMute::flagTextChat);
        const bool voice = mutes->isMuted(id, LLMute::flagVoiceChat);
        if (text && voice) { return kvtr("blocked"); }
        if (voice) { return kvtr("voice blocked"); }
        if (text) { return kvtr("text blocked"); }
        return kvtr("blocked");
    }

    void chip(TextList& text, const LLRect& rc, const std::string& label, const LLColor4& colour, bool hovered, bool enabled)
    {
        const bool hot = hovered && enabled;
        if (!kvui::plate(rc, colour, enabled, hovered, false, false, colour == kBad))
        {
            box(rc, hot ? withAlpha(colour, 0.2f) : LLColor4(0.f, 0.f, 0.f, 0.35f));
            gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
            dx_rect_2d(rc, hot ? withAlpha(colour, 0.9f) : kvpalette::veil(0.12f), false);
        }
        DXFont* font = DXFont::getFontSansSerifSmall();
        addText(text, fitText(font, label, rc.getWidth() - 4), font, (rc.mLeft + rc.mRight) / 2, (rc.mTop + rc.mBottom) / 2,
                !enabled ? kMute : (colour == kBad ? kBad : (hot ? kText : kDim)), DXFont::HCENTER, DXFont::VCENTER);
    }
}

LLFloaterIMSessionTab* KVChatPeople::tab()
{
    for (LLView* view = getParent(); view; view = view->getParent())
    {
        if (LLFloaterIMSessionTab* found = dynamic_cast<LLFloaterIMSessionTab*>(view)) { return found; }
    }
    return nullptr;
}

const LLUUID* KVChatPeople::rowAt(S32 x, S32 y) const
{
    for (const auto& row : mRows)
    {
        if (row.first.pointInRect(x, y)) { return &row.second; }
    }
    return nullptr;
}

bool KVChatPeople::select(const uuid_vec_t& ids)
{
    LLFloaterIMSessionTab* floater = tab();
    LLFloaterIMContainer* im = LLFloaterIMContainer::findInstance();
    return floater && im && !ids.empty() && im->kvSelectParticipants(floater->getKey().asUUID(), ids);
}

void KVChatPeople::draw()
{
    mHits.clear();
    mRows.clear();
    fillParent();

    LLFloaterIMSessionTab* floater = tab();
    LLFloaterIMContainer* im = LLFloaterIMContainer::findInstance();
    if (!floater || !im) { return; }

    box(LLRect(0, getRect().getHeight(), 1, 0), kvpalette::veil(0.12f));

    const LLUUID session_id = floater->getKey().asUUID();
    LLIMModel::LLIMSession* session = session_id.notNull() ? LLIMModel::instance().findIMSession(session_id) : nullptr;
    if (session && session->isP2PSessionType())
    {
        drawCard(im, session->mOtherParticipantID, session->mName);
    }
    else
    {
        drawList(im, floater, session_id);
    }
    LLView::draw();
}

void KVChatPeople::drawCard(LLFloaterIMContainer* im, const LLUUID& other, const std::string& name)
{
    const LLColor4 accent = accentColor(this);
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifSmallBold();
    const S32 width = getRect().getWidth(), height = getRect().getHeight();
    TextList text;

    addText(text, kvtr("PERSON"), bold, 8, height - 12, accent, DXFont::LEFT, DXFont::VCENTER);
    box(LLRect(0, height - HEAD_H, width, height - HEAD_H - 1), withAlpha(accent, 0.35f));

    const S32 mid = width / 2;
    disc(text, (F32)mid, (F32)(height - 62), 28.f, other, name, DXFont::getFontSansSerifBig());
    const bool friends = LLAvatarTracker::instance().isBuddy(other);
    const bool online = friends && LLAvatarTracker::instance().isBuddyOnline(other);
    if (friends)
    {
        gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
        fillCircle((F32)mid + 21.f, (F32)(height - 82), 6.f, kBg, 16);
        fillCircle((F32)mid + 21.f, (F32)(height - 82), 4.5f, online ? kLive : kMute, 16);
    }
    addText(text, fitText(bold, name, width - 12), bold, mid, height - 102, kText, DXFont::HCENTER, DXFont::VCENTER);
    // only friends tell us whether they are here
    const std::string blocked_here = blockedNote(other);
    const std::string standing = !friends ? kvtr("Not on your friends list")
        : (online ? kvtr("Online") : kvtr("Offline")) + "  -  " + kvtr("friend");
    addText(text, blocked_here.empty() ? standing
            : (blocked_here == kvtr("voice blocked") ? kvtr("Voice blocked by you")
            : (blocked_here == kvtr("text blocked") ? kvtr("Text blocked by you") : kvtr("Blocked by you"))), sm, mid, height - 116,
            blocked_here.empty() ? kMute : kBad, DXFont::HCENTER, DXFont::VCENTER);

    const uuid_vec_t one(1, other);
    S32 top = height - 128;
    S32 column = 0;
    const S32 half = (width - 15) / 2;
    auto button = [&](const std::string& label, const std::string& command, const std::string& rule, const LLColor4& colour)
    {
        const LLRect rc(6 + column * (half + 3), top, 6 + column * (half + 3) + half, top - 21);
        // the same rules the right-click menu uses
        uuid_vec_t ids = one;
        const bool enabled = rule.empty() || im->enableContextMenuItem(rule, ids);
        chip(text, rc, label, colour, over(rc), enabled);
        if (enabled)
        {
            mHits.push_back({ rc, [im, command, one]()
            {
                uuid_vec_t chosen = one;
                im->doToParticipants(command, chosen);
            }, std::string() });
        }
        if (++column == 2)
        {
            column = 0;
            top -= 24;
        }
    };
    const bool is_friend = LLAvatarActions::isFriend(other);
    button(kvtr("PROFILE"), "view_profile", "can_view_profile", accent);
    button(kvtr("CALL"), "voice_call", "can_call", accent);
    button(kvtr("TELEPORT"), "offer_teleport", "can_offer_teleport", accent);
    button(kvtr("REQUEST TP"), "request_teleport", "can_offer_teleport", accent);
    button(kvtr("PAY"), "pay", "can_pay", accent);
    button(kvtr("SHARE"), "share", "can_share", accent);
    button(kvtr("MAP"), "map", "can_show_on_map", accent);
    button(kvtr("ZOOM IN"), "zoom_in", "can_zoom_in", accent);
    button(is_friend ? kvtr("UNFRIEND") : kvtr("ADD FRIEND"), is_friend ? "remove_friend" : "add_friend", std::string(), accent);
    button(kvtr("INVITE..."), "invite_to_group", "can_invite", accent);

    top -= 6;
    {
        const LLRect rc(6, top, 6 + half, top - 21);
        const bool blocked = LLAvatarActions::isBlocked(other);
        const bool enabled = blocked || LLAvatarActions::canBlock(other);
        chip(text, rc, blocked ? kvtr("UNBLOCK") : kvtr("BLOCK"), kBad, over(rc), enabled);
        if (enabled) { mHits.push_back({ rc, [other]() { LLAvatarActions::toggleBlock(other); }, std::string() }); }
        column = 1;
        button(kvtr("REPORT"), "report_abuse", std::string(), accent);
    }
    flushText(text);
}

void KVChatPeople::drawList(LLFloaterIMContainer* im, LLFloaterIMSessionTab* floater, const LLUUID& session_id)
{
    const LLColor4 accent = accentColor(this);
    DXFont* sm = DXFont::getFontSansSerifSmall();
    DXFont* bold = DXFont::getFontSansSerifSmallBold();
    const S32 width = getRect().getWidth(), height = getRect().getHeight();
    const bool nearby = session_id.isNull();
    TextList text;

    LLSpeakerMgr* speakers = nearby ? static_cast<LLSpeakerMgr*>(LLLocalSpeakerMgr::getInstance())
                                    : LLIMModel::instance().getSpeakerManager(session_id);

    addText(text, nearby ? kvtr("PEOPLE HERE") : kvtr("PARTICIPANTS"), bold, 8, height - 12, accent, DXFont::LEFT, DXFont::VCENTER);
    box(LLRect(0, height - HEAD_H, width, height - HEAD_H - 1), withAlpha(accent, 0.35f));

    // names, and who is about, stay out of sight while restricted
    if (gKRlv.isRestricted("shownames") || (nearby && gKRlv.isRestricted("shownearby")))
    {
        addText(text, kvtr("Hidden by a restriction"), sm, width / 2, height - HEAD_H - 20, kMute, DXFont::HCENTER, DXFont::VCENTER);
        flushText(text);
        mPicked.clear();
        return;
    }

    // the order is the classic list's, kept in step with it
    const U32 order = im->mConversationViewModel.getSorter().getSortOrderParticipants();
    const bool by_distance = nearby && order == LLConversationFilter::SO_DISTANCE;
    const bool by_name = order == LLConversationFilter::SO_NAME;
    {
        const std::string label = by_distance ? kvtr("DISTANCE") : (by_name ? kvtr("NAME") : kvtr("RECENT"));
        const LLRect rc(width - 68, height - 3, width - 4, height - 21);
        chip(text, rc, label, accent, over(rc), true);
        mHits.push_back({ rc, [im, by_distance, by_name, nearby]()
        {
            const LLConversationFilter::ESortOrderType next = by_name ? LLConversationFilter::SO_DATE
                : (by_distance ? LLConversationFilter::SO_NAME
                : (nearby ? LLConversationFilter::SO_DISTANCE : LLConversationFilter::SO_NAME));
            im->setSortOrderParticipants(next);
        }, kvtr("Change the order of the list") });
    }

    if (nearby && mDistanceAge.getElapsedTimeF32() > 0.25f)
    {
        mDistanceAge.reset();
        mDistances.clear();
        uuid_vec_t ids;
        std::vector<LLVector3d> positions;
        const LLVector3d me = gAgent.getPositionGlobal();
        LLWorld::getInstance()->getAvatars(&ids, &positions, me, gSavedSettings.getF32("NearMeRange"));
        for (size_t i = 0; i < ids.size() && i < positions.size(); ++i)
        {
            mDistances[ids[i]] = (F32)dist_vec(positions[i], me);
        }
    }

    struct Person { LLUUID id; std::string name; F64 time; F32 distance; };
    std::vector<Person> people;
    if (LLParticipantList* list = floater->getParticipantList())
    {
        for (auto it = list->getChildrenBegin(); it != list->getChildrenEnd(); ++it)
        {
            LLConversationItem* item = dynamic_cast<LLConversationItem*>((*it).get());
            if (!item) { continue; }
            Person person;
            person.id = item->getUUID();
            person.name = item->getDisplayName();
            person.time = 0.0;
            item->getTime(person.time);
            const auto found = mDistances.find(person.id);
            person.distance = person.id == gAgentID ? 0.f : (found == mDistances.end() ? -1.f : found->second);
            people.push_back(person);
        }
    }
    std::stable_sort(people.begin(), people.end(), [by_distance, by_name](const Person& a, const Person& b)
    {
        if (by_distance) { return (a.distance < 0.f ? 1e9f : a.distance) < (b.distance < 0.f ? 1e9f : b.distance); }
        if (by_name) { return LLStringUtil::compareInsensitive(a.name, b.name) < 0; }
        return a.time > b.time;
    });

    // may this resident moderate here
    bool voice_moderator = false;
    bool text_moderator = false;
    bool may_ban = false;
    if (nearby)
    {
        voice_moderator = LLNearbyVoiceModeration::getInstance()->isNearbyChatModerator();
    }
    else if (speakers && gAgent.isInGroup(session_id))
    {
        LLPointer<LLSpeaker> self = speakers->findSpeaker(gAgentID);
        voice_moderator = text_moderator = self.notNull() && self->mIsModerator;
        may_ban = gAgent.hasPowerInGroup(session_id, GP_GROUP_BAN_ACCESS) && gAgent.hasPowerInGroup(session_id, GP_ROLE_REMOVE_MEMBER);
    }
    const S32 foot = (voice_moderator || may_ban) ? 92 : 0;

    const S32 list_top = height - HEAD_H - 2;
    mScrollMax = std::max(0, mContent - (list_top - foot));
    mScroll = std::clamp(mScroll, 0, mScrollMax);
    S32 y = list_top + mScroll;
    flushText(text);
    {
        LLLocalClipRect clip(LLRect(1, list_top, width, foot));
        for (const Person& person : people)
        {
            const LLRect rc(2, y, width, y - ROW_H);
            y -= ROW_H;
            if (rc.mBottom > list_top || rc.mTop < foot) { continue; }
            const LLRect hit(rc.mLeft, std::min(rc.mTop, list_top), rc.mRight, std::max(rc.mBottom, foot));
            mRows.push_back({ hit, person.id });

            const bool picked = mPicked.count(person.id) > 0;
            const bool hovered = over(hit);
            if (picked) { box(rc, withAlpha(accent, 0.16f)); }
            else if (hovered) { box(rc, kvpalette::veil(0.04f)); }

            const F32 cy = (F32)(rc.mTop + rc.mBottom) / 2.f;
            disc(text, 15.f, cy, 10.f, person.id, person.name, sm);

            LLPointer<LLSpeaker> speaker = speakers ? speakers->findSpeaker(person.id) : LLPointer<LLSpeaker>();
            S32 right = width - 6;
            if (hovered && person.id != gAgentID)
            {
                const S32 info_width = std::max(42, (S32)bold->getWidth(kvtr("INFO")) + 12);
                const LLRect info(right - info_width, (S32)cy + 10, right, (S32)cy - 10);
                box(info, withAlpha(accent, over(info) ? 0.75f : 0.45f));
                gDX.getTexUnit(0)->unbind(DXTexUnit::TT_TEXTURE);
                dx_rect_2d(info, accent, false);
                addText(text, kvtr("INFO"), bold, (info.mLeft + info.mRight) / 2, (S32)cy, kvpalette::light() ? kText : LLColor4::white,
                        DXFont::HCENTER, DXFont::VCENTER);
                const LLUUID id = person.id;
                mHits.push_back({ info, [id]() { LLAvatarActions::showProfile(id); }, kvtr("Profile") });
                right -= info_width + 4;
            }
            std::string note;
            LLColor4 note_colour = kMute;
            const std::string blocked = blockedNote(person.id);
            if (!blocked.empty())
            {
                note = blocked;
                note_colour = kBad;
            }
            else if (speaker.notNull() && (speaker->mModeratorMutedVoice || speaker->mModeratorMutedText
                                      || speaker->mStatus == LLSpeaker::STATUS_MUTED))
            {
                note = kvtr("muted");
                note_colour = kAmber;
            }
            else if (speaker.notNull() && speaker->mIsModerator)
            {
                note = kvtr("mod");
                note_colour = accent;
            }
            else if (nearby && person.distance >= 0.f && person.id != gAgentID)
            {
                note = llformat("%.0f m", person.distance);
            }
            if (!note.empty())
            {
                addText(text, note, sm, right, (S32)cy, note_colour, DXFont::RIGHT, DXFont::VCENTER);
                right -= sm->getWidth(note) + 6;
            }
            if (speaker.notNull() && speaker->mStatus == LLSpeaker::STATUS_SPEAKING)
            {
                static const S32 kBars[3] = { 4, 10, 6 };
                for (S32 i = 0; i < 3; ++i)
                {
                    box(LLRect(right - 11 + i * 4, (S32)cy - 5 + kBars[i], right - 9 + i * 4, (S32)cy - 5), kLive);
                }
                right -= 16;
            }
            addText(text, fitText(sm, person.name, right - 30), sm, 30, (S32)cy, person.id == gAgentID ? kDim : kText,
                    DXFont::LEFT, DXFont::VCENTER);
        }
        flushText(text);
    }
    mContent = list_top + mScroll - y;

    if (foot)
    {
        box(LLRect(1, foot, width, foot - 1), kvpalette::veil(0.12f));
        addText(text, kvtr("MODERATOR"), bold, 8, foot - 10, kAmber, DXFont::LEFT, DXFont::VCENTER);

        // the one acted on, if just one other is picked
        const LLUUID chosen = mPicked.size() == 1 && *mPicked.begin() != gAgentID ? *mPicked.begin() : LLUUID::null;
        LLPointer<LLSpeaker> speaker = speakers && chosen.notNull() ? speakers->findSpeaker(chosen) : LLPointer<LLSpeaker>();
        const S32 half = (width - 15) / 2;
        auto button = [&](S32 column, S32 row, const std::string& label, const LLColor4& colour, bool enabled,
                          const std::string& tip, std::function<void()> press)
        {
            const S32 top = foot - 20 - row * 23;
            const LLRect rc(6 + column * (half + 3), top, 6 + column * (half + 3) + half, top - 20);
            chip(text, rc, label, colour, over(rc), enabled);
            if (enabled) { mHits.push_back({ rc, press, tip }); }
        };
        auto everyone = [this](const std::string& command)
        {
            return [this, command]()
            {
                // the classic call works out the conversation from the selection
                LLFloaterIMContainer* container = LLFloaterIMContainer::findInstance();
                if (container && select(uuid_vec_t(1, gAgentID))) { container->moderateVoice(command, gAgentID); }
            };
        };
        button(0, 0, kvtr("MUTE ALL"), accent, voice_moderator, kvtr("Mute everyone's voice"), everyone("mute_all"));
        button(1, 0, kvtr("UNMUTE ALL"), accent, voice_moderator, kvtr("Allow everyone to speak"), everyone("unmute_all"));

        const bool in_voice = speaker.notNull() && speaker->isInVoiceChannel();
        const bool voice_muted = speaker.notNull() && (speaker->mModeratorMutedVoice || speaker->mStatus == LLSpeaker::STATUS_MUTED);
        button(0, 1, voice_muted ? kvtr("UNMUTE") : kvtr("MUTE"), accent, voice_moderator && in_voice, kvtr("The picked person's voice"), [this, chosen]()
        {
            LLFloaterIMContainer* container = LLFloaterIMContainer::findInstance();
            if (container && select(uuid_vec_t(1, chosen))) { container->moderateVoice("selected", chosen); }
        });
        const bool text_muted = speaker.notNull() && speaker->mModeratorMutedText;
        button(1, 1, text_muted ? kvtr("TEXT: OFF") : kvtr("TEXT: ON"), accent, text_moderator && speaker.notNull(),
               kvtr("Whether the picked person may type here"), [this, chosen]()
        {
            LLFloaterIMContainer* container = LLFloaterIMContainer::findInstance();
            if (container && select(uuid_vec_t(1, chosen))) { container->toggleAllowTextChat(chosen); }
        });
        if (!nearby)
        {
            button(0, 2, kvtr("BAN..."), kBad, may_ban && chosen.notNull(), kvtr("Ban the picked person from the group"), [this, chosen]()
            {
                if (!select(uuid_vec_t(1, chosen))) { return; }
                LLAvatarName av_name;
                LLAvatarNameCache::get(chosen, &av_name);
                LLSD args;
                args["AVATAR_NAME"] = av_name.getUserName();
                const LLHandle<LLView> handle = getHandle();
                // asked first: this sits one click away, unlike in a menu
                LLNotificationsUtil::add("BanGroupMemberWarning", args, LLSD(), [handle, chosen](const LLSD& n, const LLSD& r)
                {
                    KVChatPeople* self = static_cast<KVChatPeople*>(handle.get());
                    LLFloaterIMContainer* container = LLFloaterIMContainer::findInstance();
                    // chosen again: the selection may have moved while the question was up
                    if (LLNotificationsUtil::getSelectedOption(n, r) == 0 && self && container
                        && self->select(uuid_vec_t(1, chosen)) && container->canBanSelectedMember(chosen))
                    {
                        container->banSelectedMember(chosen);
                    }
                });
            });
        }
        addText(text, chosen.isNull() ? kvtr("Pick a person") : "", sm, width - 8, foot - 10, kMute, DXFont::RIGHT, DXFont::VCENTER);
    }
    flushText(text);
}

bool KVChatPeople::handleMouseDown(S32 x, S32 y, MASK mask)
{
    if (KVChatView::handleMouseDown(x, y, mask)) { return true; }
    if (const LLUUID* id = rowAt(x, y))
    {
        if (mask & MASK_CONTROL)
        {
            if (!mPicked.erase(*id)) { mPicked.insert(*id); }
        }
        else
        {
            mPicked.clear();
            mPicked.insert(*id);
        }
        return true;
    }
    return false;
}

bool KVChatPeople::handleDoubleClick(S32 x, S32 y, MASK mask)
{
    if (const LLUUID* id = rowAt(x, y))
    {
        if (*id != gAgentID) { LLAvatarActions::startIM(*id); }
        return true;
    }
    return handleMouseDown(x, y, mask);
}

bool KVChatPeople::handleRightMouseDown(S32 x, S32 y, MASK mask)
{
    const LLUUID* id = rowAt(x, y);
    LLFloaterIMContainer* im = LLFloaterIMContainer::findInstance();
    if (!id || !im) { return false; }
    if (!mPicked.count(*id))
    {
        mPicked.clear();
        mPicked.insert(*id);
    }
    if (select(uuid_vec_t(mPicked.begin(), mPicked.end())))
    {
        im->kvPopMenu(this, x, y);
    }
    return true;
}

bool KVChatPeople::handleScrollWheel(S32 x, S32 y, S32 clicks)
{
    mScroll = std::clamp(mScroll + clicks * ROW_H, 0, mScrollMax);
    return true;
}
