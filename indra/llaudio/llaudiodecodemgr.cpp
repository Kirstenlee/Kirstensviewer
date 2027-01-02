/**
 * @file llaudiodecodemgr.cpp
 *
 * $LicenseInfo:firstyear=2003&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2010, Linden Research, Inc.
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation;
 * version 2.1 of the License only.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301  USA
 *
 * Linden Research, Inc., 945 Battery Street, San Francisco, CA  94111  USA
 * $/LicenseInfo$
 */

#include "linden_common.h"
#include <atomic>

#include "llaudiodecodemgr.h"

#include "llaudioengine.h"
#include "lllfsthread.h"
#include "llfilesystem.h"
#include "llstring.h"
#include "lldir.h"
#include "llfile.h"
#include "llendianswizzle.h"
#include "llassetstorage.h"
#include "llrefcount.h"
#include "threadpool.h"
#include "workqueue.h"

#include "llvorbisencode.h"

#include "vorbis/codec.h"
#include "vorbis/vorbisfile.h"
#include <iterator>
#include <deque>

extern LLAudioEngine* gAudiop;

static const S32 WAV_HEADER_SIZE = 44;

// +-------------------------------------------------------------------------+
// | LEGEND                                                                  |
// +-------------------------------------------------------------------------+
// llaudiodecodemgr: turns cached ogg vorbis sounds into .dsf WAV files.
//
//   [LL]   Linden logic or structure retained
//   [S24]  written by S24
//
// Sections: DECODE STATE, VORBIS CALLBACKS, DECODING, DECODE QUEUE,
//           PUBLIC INTERFACE

// +-------------------------------------------------------------------------+
// | DECODE STATE - one sound being decoded                                  |
// +-------------------------------------------------------------------------+

// [LL] Ref counted: shared by the worker, the file writer and the main thread.
class LLVorbisDecodeState : public LLThreadSafeRefCount
{
public:
	class WriteResponder : public LLLFSThread::Responder
	{
	public:
		WriteResponder(LLVorbisDecodeState* decoder) : mDecoder(decoder) {}
		~WriteResponder() {}
		void completed(S32 bytes)
		{
			mDecoder->ioComplete(bytes);
		}
		LLPointer<LLVorbisDecodeState> mDecoder;
	};

	LLVorbisDecodeState(const LLUUID& uuid, const std::string& out_filename);

	bool initDecode();
	bool decodeSection(); // Return true if done.
	bool finishDecode();

	void flushBadFile();

	void ioComplete(S32 bytes) { mBytesRead = bytes; }
	bool isValid() const { return mValid; }
	bool isDone() const { return mDone; }
	const LLUUID& getUUID() const { return mUUID; }

protected:
	virtual ~LLVorbisDecodeState();

	// [S24] Release the vorbis stream and its input file; safe to repeat.
	void closeInput();

	bool mValid;
	bool mDone;
	std::atomic<S32> mBytesRead;
	LLUUID mUUID;

	std::vector<U8> mWAVBuffer;
	std::string mOutFilename;
	LLLFSThread::handle_t mFileHandle;

	LLFileSystem* mInFilep;
	OggVorbis_File mVF;
	S32 mCurrentSection;
};

// +-------------------------------------------------------------------------+
// | VORBIS CALLBACKS - read the asset cache                                 |
// +-------------------------------------------------------------------------+

// [LL] read_func
static size_t cache_read(void* ptr, size_t size, size_t nmemb, void* datasource)
{
	LLFileSystem* file = (LLFileSystem*)datasource;

	if (file->read((U8*)ptr, (S32)(size * nmemb)))	/*Flawfinder: ignore*/
	{
		S32 read = file->getLastBytesRead();
		return  read / size;	/*Flawfinder: ignore*/
	}
	else
	{
		return 0;
	}
}

// [LL] seek_func
static S32 cache_seek(void* datasource, ogg_int64_t offset, S32 whence)
{
	LLFileSystem* file = (LLFileSystem*)datasource;

	// cache has 31-bit files
	if (offset > S32_MAX)
	{
		return -1;
	}

	S32 origin;
	switch (whence) {
	case SEEK_SET:
		origin = 0;
		break;
	case SEEK_END:
		origin = file->getSize();
		break;
	case SEEK_CUR:
		origin = -1;
		break;
	default:
		LL_ERRS("AudioEngine") << "Invalid whence argument to cache_seek" << LL_ENDL;
		return -1;
	}

	if (file->seek((S32)offset, origin))
	{
		return 0;
	}
	else
	{
		return -1;
	}
}

// [LL] close_func: owns and deletes the file.
static S32 cache_close(void* datasource)
{
	LLFileSystem* file = (LLFileSystem*)datasource;
	delete file;
	return 0;
}

// [LL] tell_func
static long cache_tell(void* datasource)
{
	LLFileSystem* file = (LLFileSystem*)datasource;
	return file->tell();
}

// +-------------------------------------------------------------------------+
// | DECODING - worker thread                                                |
// +-------------------------------------------------------------------------+

// [S24] Little endian writes for the WAV header.
static void put_le16(U8* p, U16 v)
{
	p[0] = v & 0xFF;
	p[1] = (v >> 8) & 0xFF;
}

static void put_le32(U8* p, U32 v)
{
	put_le16(p, v & 0xFFFF);
	put_le16(p + 2, v >> 16);
}

// [LL] Set up an empty state.
LLVorbisDecodeState::LLVorbisDecodeState(const LLUUID& uuid, const std::string& out_filename)
{
	mDone = false;
	mValid = false;
	mBytesRead = -1;
	mUUID = uuid;
	mInFilep = nullptr;
	mCurrentSection = 0;
	mOutFilename = out_filename;
	mFileHandle = LLLFSThread::nullHandle();

	// closeInput() relies on a zeroed stream
	memset(&mVF, 0, sizeof(mVF));
}

// [LL] Free whatever is still open.
LLVorbisDecodeState::~LLVorbisDecodeState()
{
	closeInput();
}

// [S24] ov_clear() frees the file once open; before that it is ours.
void LLVorbisDecodeState::closeInput()
{
	if (mVF.datasource)
	{
		ov_clear(&mVF); // deletes the file through cache_close
	}
	else
	{
		delete mInFilep;
	}
	mInFilep = nullptr;
	memset(&mVF, 0, sizeof(mVF));
}

// [LL] Open the stream, reject bad assets and build the WAV header.
bool LLVorbisDecodeState::initDecode()
{
	ov_callbacks cache_callbacks;
	cache_callbacks.read_func = cache_read;
	cache_callbacks.seek_func = cache_seek;
	cache_callbacks.close_func = cache_close;
	cache_callbacks.tell_func = cache_tell;

	LL_DEBUGS("AudioEngine") << "Initing decode from vfile: " << mUUID << LL_ENDL;

	mInFilep = new LLFileSystem(mUUID, LLAssetType::AT_SOUND);
	if (!mInFilep->getSize())
	{
		LL_WARNS("AudioEngine") << "unable to open vorbis source vfile for reading" << LL_ENDL;
		delete mInFilep;
		mInFilep = nullptr;
		return false;
	}

	S32 r = ov_open_callbacks(mInFilep, &mVF, NULL, 0, cache_callbacks);
	if (r < 0)
	{
		LL_WARNS("AudioEngine") << r << " Input to vorbis decode does not appear to be an Ogg bitstream: " << mUUID << LL_ENDL;
		memset(&mVF, 0, sizeof(mVF)); // a failed open must not look open
		return false;
	}

	const ogg_int64_t total_samples = ov_pcm_total(&mVF, -1);
	vorbis_info* vi = ov_info(&mVF, -1);

	bool abort_decode = false;

	if (vi)
	{
		if (vi->channels < 1 || vi->channels > LLVORBIS_CLIP_MAX_CHANNELS)
		{
			abort_decode = true;
			LL_WARNS("AudioEngine") << "Bad channel count: " << vi->channels << LL_ENDL;
		}
	}
	else // !vi
	{
		abort_decode = true;
		LL_WARNS("AudioEngine") << "No default bitstream found" << LL_ENDL;
	}

	if (total_samples <= 0 || total_samples > (ogg_int64_t)LLVORBIS_CLIP_REJECT_SAMPLES)
	{
		abort_decode = true;
		LL_WARNS("AudioEngine") << "Illegal sample count: " << total_samples << LL_ENDL;
	}

	// only a validated count goes into the size estimate
	const S32 sample_count = abort_decode ? 0 : (S32)total_samples;
	size_t size_guess = (size_t)sample_count;
	size_guess *= (vi ? vi->channels : 1);
	size_guess *= 2;
	size_guess += 2048;

	if (size_guess > LLVORBIS_CLIP_REJECT_SIZE)
	{
		abort_decode = true;
		LL_WARNS("AudioEngine") << "Illegal sample size: " << size_guess << LL_ENDL;
	}

	if (abort_decode)
	{
		LL_WARNS("AudioEngine") << "Canceling initDecode. Bad asset: " << mUUID << LL_ENDL;
		vorbis_comment* comment = ov_comment(&mVF, -1);
		if (comment && comment->vendor)
		{
			LL_WARNS("AudioEngine") << "Bad asset encoded by: " << comment->vendor << LL_ENDL;
		}
		closeInput();
		return false;
	}

	try
	{
		mWAVBuffer.reserve(size_guess);
		mWAVBuffer.resize(WAV_HEADER_SIZE);
	}
	catch (std::bad_alloc&)
	{
		LL_WARNS("AudioEngine") << "Out of memory when trying to alloc buffer: " << size_guess << LL_ENDL;
		closeInput();
		return false;
	}

	// PCM16 WAV header; the two lengths are filled in by finishDecode()
	const U16 channels = (U16)vi->channels;
	const U32 rate = (U32)vi->rate;
	U8* wav = mWAVBuffer.data();
	memcpy(wav, "RIFF", 4);
	put_le32(wav + 4, 0);
	memcpy(wav + 8, "WAVEfmt ", 8);
	put_le32(wav + 16, 16);					// fmt chunk size
	put_le16(wav + 20, 1);					// PCM
	put_le16(wav + 22, channels);
	put_le32(wav + 24, rate);
	put_le32(wav + 28, rate * channels * 2);	// bytes per second
	put_le16(wav + 32, (U16)(channels * 2));	// block align
	put_le16(wav + 34, 16);					// bits per sample
	memcpy(wav + 36, "data", 4);
	put_le32(wav + 40, 0);

	return true;
}

// [LL] Decode one block; true when finished.
bool LLVorbisDecodeState::decodeSection()
{
	if (!mInFilep)
	{
		LL_WARNS("AudioEngine") << "No cache file to decode in vorbis!" << LL_ENDL;
		return true;
	}
	if (mDone)
	{
		return true;
	}
	char pcmout[4096];	/*Flawfinder: ignore*/

	bool eof = false;
	long ret = ov_read(&mVF, pcmout, sizeof(pcmout), 0, 2, 1, &mCurrentSection);
	if (ret == 0)
	{
		/* EOF */
		eof = true;
		mDone = true;
		mValid = true;
	}
	else if (ret < 0)
	{

		LL_WARNS("AudioEngine") << "BAD vorbis decode in decodeSection." << LL_ENDL;

		mValid = false;
		mDone = true;
		// We're done, return TRUE.
		return true;
	}
	else
	{
		// the stream can deliver more than its header declared
		if (mWAVBuffer.size() + (size_t)ret > (size_t)WAV_HEADER_SIZE + LLVORBIS_CLIP_REJECT_SIZE)
		{
			LL_WARNS("AudioEngine") << "Decoded size exceeds limit for " << mUUID << LL_ENDL;
			mValid = false;
			mDone = true;
			return true;
		}
		mWAVBuffer.insert(mWAVBuffer.end(), pcmout, pcmout + ret);
	}
	return eof;
}

// [LL] First call starts the .dsf write, later calls poll it. True when finished.
bool LLVorbisDecodeState::finishDecode()
{
	if (!isValid())
	{
		LL_WARNS("AudioEngine") << "Bogus vorbis decode state for " << getUUID() << ", aborting!" << LL_ENDL;
		return true; // We've finished
	}

	if (mFileHandle == LLLFSThread::nullHandle())
	{
		closeInput();

		S32 data_length = static_cast<S32>(mWAVBuffer.size()) - WAV_HEADER_SIZE;
		put_le32(&mWAVBuffer[40], (U32)data_length);
		data_length += 36; // RIFF length
		put_le32(&mWAVBuffer[4], (U32)data_length);

		if (36 == data_length)
		{
			LL_WARNS("AudioEngine") << "BAD Vorbis decode in finishDecode!" << LL_ENDL;
			mValid = false;
			return true;
		}
		// crossfade both ends to hide the vorbis loop point pop
		{
			S16* samplep;
			S32 i;
			S32 fade_length;
			char pcmout[4096];		/*Flawfinder: ignore*/

			fade_length = llmin((S32)128, (S32)(data_length - 36) / 8);
			if ((S32)mWAVBuffer.size() >= (WAV_HEADER_SIZE + 2 * fade_length))
			{
				memcpy(pcmout, &mWAVBuffer[WAV_HEADER_SIZE], (2 * fade_length));	/*Flawfinder: ignore*/
			}
			llendianswizzle(&pcmout, 2, fade_length);

			samplep = (S16*)pcmout;
			for (i = 0; i < fade_length; i++)
			{
				*samplep = llfloor((F32)*samplep * ((F32)i / (F32)fade_length));
				samplep++;
			}

			llendianswizzle(&pcmout, 2, fade_length);
			if ((WAV_HEADER_SIZE + (2 * fade_length)) < (S32)mWAVBuffer.size())
			{
				memcpy(&mWAVBuffer[WAV_HEADER_SIZE], pcmout, (2 * fade_length));	/*Flawfinder: ignore*/
			}
			S32 near_end = static_cast<S32>(mWAVBuffer.size()) - (2 * fade_length);
			if ((S32)mWAVBuffer.size() >= (near_end + 2 * fade_length))
			{
				memcpy(pcmout, &mWAVBuffer[near_end], (2 * fade_length));	/*Flawfinder: ignore*/
			}
			llendianswizzle(&pcmout, 2, fade_length);

			samplep = (S16*)pcmout;
			for (i = fade_length - 1; i >= 0; i--)
			{
				*samplep = llfloor((F32)*samplep * ((F32)i / (F32)fade_length));
				samplep++;
			}

			llendianswizzle(&pcmout, 2, fade_length);
			if (near_end + (2 * fade_length) <= (S32)mWAVBuffer.size())
			{
				memcpy(&mWAVBuffer[near_end], pcmout, (2 * fade_length));/*Flawfinder: ignore*/
			}
		}

		mBytesRead = -1;
		mFileHandle = LLLFSThread::sLocal->write(mOutFilename, &mWAVBuffer[0], 0, static_cast<S32>(mWAVBuffer.size()),
			new WriteResponder(this));
	}

	if (mFileHandle != LLLFSThread::nullHandle())
	{
		if (mBytesRead >= 0)
		{
			if (mBytesRead != static_cast<S32>(mWAVBuffer.size()))
			{
				LL_WARNS("AudioEngine") << "Unable to write file in LLVorbisDecodeState::finishDecode" << LL_ENDL;
				LLFile::remove(mOutFilename); // never leave a truncated .dsf
				mValid = false;
				return true; // we've finished
			}
		}
		else
		{
			return false; // not done
		}
	}

	mDone = true;

	LL_DEBUGS("AudioEngine") << "Finished decode for " << getUUID() << LL_ENDL;

	return true;
}

// [LL] Drop a bad asset from the cache.
void LLVorbisDecodeState::flushBadFile()
{
	if (mInFilep)
	{
		LL_WARNS("AudioEngine") << "Flushing bad vorbis file from cache for " << mUUID << LL_ENDL;
		mInFilep->remove();
	}
}

// +-------------------------------------------------------------------------+
// | DECODE QUEUE - main thread                                              |
// +-------------------------------------------------------------------------+

// [LL] Pending ids, and the decodes in flight (null until the worker returns).
class LLAudioDecodeMgr::Impl
{
	friend class LLAudioDecodeMgr;
	Impl();
public:

	void processQueue();

	void startMoreDecodes();
	void enqueueFinishAudio(const LLUUID& decode_id, LLPointer<LLVorbisDecodeState>& decode_state);
	void checkDecodesFinished();

protected:
	std::deque<LLUUID> mDecodeQueue;
	std::map<LLUUID, LLPointer<LLVorbisDecodeState>> mDecodes;
};

// [LL] Worker entry; null means the decode failed.
static LLPointer<LLVorbisDecodeState> beginDecodingAndWritingAudio(const LLUUID& decode_id);

// [LL] True once the sound is written and its flags are set.
static bool tryFinishAudio(const LLUUID& decode_id, LLPointer<LLVorbisDecodeState> decode_state);

// [LL] Nothing to set up.
LLAudioDecodeMgr::Impl::Impl()
{
}

// [LL] Finish what is ready, then start more.
void LLAudioDecodeMgr::Impl::processQueue()
{
	// First, check if any audio from in-progress decodes are ready to play. If
	// so, mark them ready for playback (or errored, in case of error).
	checkDecodesFinished();

	// Second, start as many decodes from the queue as permitted
	startMoreDecodes();
}

// [LL] Fill the free decode slots.
void LLAudioDecodeMgr::Impl::startMoreDecodes()
{
	llassert_always(gAudiop);
	if (mDecodeQueue.empty())
	{
		return;
	}

	LL::WorkQueue::ptr_t main_queue = LL::WorkQueue::getInstance("mainloop");
	LL::WorkQueue::ptr_t general_queue = LL::WorkQueue::getInstance("General");
	const LL::ThreadPool::ptr_t general_thread_pool = LL::ThreadPool::getInstance("General");
	llassert_always(main_queue);
	llassert_always(general_queue);
	llassert_always(general_thread_pool);
	// two per worker keeps General busy without piling up buffers awaiting disk writes
	const size_t max_decodes = general_thread_pool->getWidth() * 2;

	while (!mDecodeQueue.empty() && mDecodes.size() < max_decodes)
	{
		const LLUUID decode_id = mDecodeQueue.front();
		mDecodeQueue.pop_front();

		// Don't decode the same file twice
		if (mDecodes.find(decode_id) != mDecodes.end())
		{
			continue;
		}
		if (gAudiop->hasDecodedFile(decode_id))
		{
			continue;
		}

		// Kick off a decode
		mDecodes[decode_id] = LLPointer<LLVorbisDecodeState>(nullptr);
		bool posted = main_queue->postTo(
			general_queue,
			[decode_id]() // on the General queue
			{
				// a throw here would skip the follow-up and keep the slot
				try
				{
					return beginDecodingAndWritingAudio(decode_id);
				}
				catch (const std::exception& e)
				{
					LL_WARNS("AudioEngine") << "Exception decoding " << decode_id << ": " << e.what() << LL_ENDL;
					return LLPointer<LLVorbisDecodeState>();
				}
			},
			[decode_id, this](LLPointer<LLVorbisDecodeState> decode_state) // back on the main thread
			{
				// no engine means shutdown; while it exists, so does this
				if (!gAudiop)
				{
					return;
				}
				enqueueFinishAudio(decode_id, decode_state);
			});
		if (!posted)
		{
			// shutting down: the follow-up will never run
			LL_WARNS() << "Tried to start decoding on shutdown" << LL_ENDL;
			mDecodes.erase(decode_id);
			break;
		}
	}
}

// [LL] Decode the asset and start writing it.
static LLPointer<LLVorbisDecodeState> beginDecodingAndWritingAudio(const LLUUID& decode_id)
{
	LL_DEBUGS() << "Decoding " << decode_id << " from audio queue!" << LL_ENDL;

	std::string                    d_path = gDirUtilp->getExpandedFilename(LL_PATH_CACHE, decode_id.asString()) + ".dsf";
	LLPointer<LLVorbisDecodeState> decode_state = new LLVorbisDecodeState(decode_id, d_path);

	if (!decode_state->initDecode())
	{
		return nullptr;
	}

	// Decode in a loop until we're done
	while (!decode_state->decodeSection())
	{
		// decodeSection does all of the work above
	}

	if (!decode_state->isValid())
	{
		// We had an error when decoding, abort.
		LL_WARNS("AudioEngine") << decode_id << " has invalid vorbis data, aborting decode" << LL_ENDL;
		decode_state->flushBadFile();
		return nullptr;
	}

	// Kick off the writing of the decoded audio to the disk cache.
	// The receiving thread can then cheaply call finishDecode() again to check
	// if writing has finished. Someone has to hold on to the refcounted
	// decode_state to prevent it from getting destroyed during write.
	decode_state->finishDecode();

	return decode_state;
}

// [LL] Handle a worker result.
void LLAudioDecodeMgr::Impl::enqueueFinishAudio(const LLUUID& decode_id, LLPointer<LLVorbisDecodeState>& decode_state)
{
	// a null result is a finished, failed decode: free the slot
	if (!decode_state)
	{
		if (LLAudioData* adp = gAudiop->getAudioData(decode_id))
		{
			adp->setHasDecodeFailed(true);
			adp->setHasLocalData(false);
			adp->setHasDecodedData(false);
			adp->setHasCompletedDecode(true);
		}
		mDecodes.erase(decode_id);
		return;
	}

	if (tryFinishAudio(decode_id, decode_state))
	{
		// Done early!
		auto decode_iter = mDecodes.find(decode_id);
		llassert(decode_iter != mDecodes.end());
		mDecodes.erase(decode_iter);
		return;
	}

	// Not done yet... enqueue it
	mDecodes[decode_id] = decode_state;
}

// [LL] Poll the pending writes.
void LLAudioDecodeMgr::Impl::checkDecodesFinished()
{
	auto decode_iter = mDecodes.begin();
	while (decode_iter != mDecodes.end())
	{
		const LLUUID& decode_id = decode_iter->first;
		const LLPointer<LLVorbisDecodeState>& decode_state = decode_iter->second;
		if (tryFinishAudio(decode_id, decode_state))
		{
			decode_iter = mDecodes.erase(decode_iter);
		}
		else
		{
			++decode_iter;
		}
	}
}

// [LL] Publish a finished decode to the audio engine.
static bool tryFinishAudio(const LLUUID& decode_id, LLPointer<LLVorbisDecodeState> decode_state)
{
	// decode_state is a file write in progress unless finished is true
	bool finished = decode_state && decode_state->finishDecode();
	if (!finished)
	{
		return false;
	}

	llassert_always(gAudiop);

	LLAudioData* adp = gAudiop->getAudioData(decode_id);
	if (!adp)
	{
		LL_WARNS("AudioEngine") << "Missing LLAudioData for decode of " << decode_id << LL_ENDL;
		return true;
	}

	bool valid = decode_state && decode_state->isValid();
	// Mark current decode finished regardless of success or failure
	adp->setHasCompletedDecode(true);
	// Flip flags for decoded data
	adp->setHasDecodeFailed(!valid);
	adp->setHasDecodedData(valid);
	// When finished decoding, there will also be a decoded wav file cached on
	// disk with the .dsf extension
	if (valid)
	{
		adp->setHasWAVLoadFailed(false);
	}

	return true;
}

// +-------------------------------------------------------------------------+
// | PUBLIC INTERFACE                                                        |
// +-------------------------------------------------------------------------+

// [LL] Create the queue.
LLAudioDecodeMgr::LLAudioDecodeMgr()
{
	mImpl = new Impl();
}

// [LL] Destroy the queue.
LLAudioDecodeMgr::~LLAudioDecodeMgr()
{
	delete mImpl;
	mImpl = nullptr;
}

// [LL] Called each audio idle.
void LLAudioDecodeMgr::processQueue()
{
	mImpl->processQueue();
}

// [LL] Queue a cached sound; false if there is no file yet.
bool LLAudioDecodeMgr::addDecodeRequest(const LLUUID& uuid)
{
	if (gAudiop && gAudiop->hasDecodedFile(uuid))
	{
		// Already have a decoded version, don't need to decode it.
		LL_DEBUGS("AudioEngine") << "addDecodeRequest for " << uuid << " has decoded file already" << LL_ENDL;
		return true;
	}

	if (gAssetStorage->hasLocalAsset(uuid, LLAssetType::AT_SOUND))
	{
		// Just put it on the decode queue.
		LL_DEBUGS("AudioEngine") << "addDecodeRequest for " << uuid << " has local asset file already" << LL_ENDL;
		if (std::find(mImpl->mDecodeQueue.begin(), mImpl->mDecodeQueue.end(), uuid) == mImpl->mDecodeQueue.end())
		{
			mImpl->mDecodeQueue.emplace_back(uuid);
		}
		return true;
	}

	LL_DEBUGS("AudioEngine") << "addDecodeRequest for " << uuid << " no file available" << LL_ENDL;
	return false;
}
