/** 
 * @file lldate.cpp
 * @author Phoenix
 * @date 2006-02-05
 * @brief Implementation of the date class
 *
 * $LicenseInfo:firstyear=2006&license=viewerlgpl$
 * Second Life Viewer Source Code
 * Copyright (C) 2010, Linden Research, Inc.
 * 
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation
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
#include "lldate.h"

#include <chrono>
#include <cmath>
#include <time.h>
#include <locale.h>
#include <string>
#include <iomanip>
#include <sstream>

#include "lltimer.h"
#include "llstring.h"
#include "llfasttimer.h"

namespace
{
    constexpr F64 DATE_USEC_PER_SEC = 1000000.0;

    // UTC calendar fields of a time given in seconds since 1970; false if no calendar year can hold it
    struct CivilTime { S32 year, month, day, hour, min, sec, usec; };

    bool toCivil(F64 seconds, CivilTime& civil)
    {
        using namespace std::chrono;
        if (!(std::abs(seconds) < 9.0e11)) // about 28000 years either side; also rejects NaN
        {
            return false;
        }
        const sys_time<microseconds> time{ microseconds(static_cast<S64>(seconds * DATE_USEC_PER_SEC)) };
        const sys_days date = floor<days>(time);
        const year_month_day ymd{ date };
        const hh_mm_ss<microseconds> clock{ time - date };
        civil.year = static_cast<int>(ymd.year());
        civil.month = static_cast<S32>(static_cast<unsigned>(ymd.month()));
        civil.day = static_cast<S32>(static_cast<unsigned>(ymd.day()));
        civil.hour = static_cast<S32>(clock.hours().count());
        civil.min = static_cast<S32>(clock.minutes().count());
        civil.sec = static_cast<S32>(clock.seconds().count());
        civil.usec = static_cast<S32>(clock.subseconds().count());
        return true;
    }

    // Seconds since 1970 of a UTC date. Days, hours, minutes and seconds past their range carry over;
    // a month outside 1-12 or a result before 1970 is refused.
    bool fromCivil(S32 year, S32 month, S32 day, S32 hour, S32 min, S32 sec, F64& seconds)
    {
        using namespace std::chrono;
        if (month < 1 || month > 12 || year < -32767 || year > 32767)
        {
            return false;
        }
        const sys_days first{ std::chrono::year(year) / std::chrono::month(month) / 1 };
        const S64 date = S64(first.time_since_epoch().count()) + day - 1;
        const S64 total = date * 86400 + S64(hour) * 3600 + S64(min) * 60 + sec;
        if (total < 0)
        {
            return false;
        }
        seconds = static_cast<F64>(total);
        return true;
    }
}


LLDate::LLDate(F64SecondsImplicit seconds_since_epoch) :
	mSecondsSinceEpoch(seconds_since_epoch.value())
{}

LLDate::LLDate(const std::string& iso8601_date)
{
	if(!fromString(iso8601_date))
	{
		LL_WARNS() << "date " << iso8601_date << " failed to parse; "
			<< "ZEROING IT OUT" << LL_ENDL;
		mSecondsSinceEpoch = DATE_EPOCH;
	}
}

std::string LLDate::asString() const
{
	std::ostringstream stream;
	toStream(stream);
	return stream.str();
}

//@ brief Converts time in seconds since EPOCH
//        to RFC 1123 compliant date format
//        E.g. 1184797044.037586 == Wednesday, 18 Jul 2007 22:17:24 GMT
//        in RFC 1123. HTTP dates are always in GMT and RFC 1123
//        is one of the standards used and the prefered format
std::string LLDate::asRFC1123() const
{
	return toHTTPDateString (std::string ("%A, %d %b %Y %H:%M:%S GMT"));
}

std::string LLDate::toLocalDateString (std::string fmt) const
{

    time_t locSeconds = (time_t) mSecondsSinceEpoch;
    struct tm * lt = localtime (&locSeconds);
    return toHTTPDateString(lt, fmt);
}

std::string LLDate::toHTTPDateString (std::string fmt) const
{

	time_t locSeconds = (time_t) mSecondsSinceEpoch;
	struct tm * gmt = gmtime (&locSeconds);
	return toHTTPDateString(gmt, fmt);
}

std::string LLDate::toHTTPDateString (tm * gmt, std::string fmt)
{

	// avoid calling setlocale() unnecessarily - it's expensive.
	static std::string prev_locale = "";
	std::string this_locale = LLStringUtil::getLocale();
	if (this_locale != prev_locale)
	{
		setlocale(LC_TIME, this_locale.c_str());
		prev_locale = this_locale;
	}

	// use strftime() as it appears to be faster than std::time_put
	char buffer[128];
	strftime(buffer, 128, fmt.c_str(), gmt);
	std::string res(buffer);
#if LL_WINDOWS
	// Convert from locale-dependant charset to UTF-8 (EXT-8524).
	res = ll_convert_string_to_utf8_string(res);
#endif
	return res;
}

void LLDate::toStream(std::ostream& s) const
{
	CivilTime civil;
	if (!toCivil(mSecondsSinceEpoch, civil))
	{
		s << "1970-01-01T00:00:00Z";
		return;
	}
	
	s << std::dec << std::setfill('0');
	s << std::right;
	s		 << std::setw(4) << civil.year
	  << '-' << std::setw(2) << civil.month
	  << '-' << std::setw(2) << civil.day
	  << 'T' << std::setw(2) << civil.hour
	  << ':' << std::setw(2) << civil.min
	  << ':' << std::setw(2) << civil.sec;
	if (civil.usec > 0)
	{
		s << '.' << std::setw(2)
		  << (int)(civil.usec / (DATE_USEC_PER_SEC / 100));
	}
	s << 'Z'
	  << std::setfill(' ');
}

bool LLDate::split(S32 *year, S32 *month, S32 *day, S32 *hour, S32 *min, S32 *sec) const
{
	CivilTime civil;
	if (!toCivil(mSecondsSinceEpoch, civil))
	{
		return false;
	}

	if (year)
		*year = civil.year;

	if (month)
		*month = civil.month;

	if (day)
		*day = civil.day;

	if (hour)
		*hour = civil.hour;

	if (min)
		*min = civil.min;

	if (sec)
		*sec = civil.sec;

	return true;
}

bool LLDate::fromString(const std::string& iso8601_date)
{
	std::istringstream stream(iso8601_date);
	return fromStream(stream);
}

bool LLDate::fromStream(std::istream& s)
{
	S32 year = 0, month = 0, day = 0, hour = 0, min = 0, sec = 0;
	int c;
	
	s >> year;
	c = s.get(); // skip the hypen
	if (c != '-') { return false; }
	s >> month;
	c = s.get(); // skip the hypen
	if (c != '-') { return false; }
	s >> day;
	
	c = s.get(); // skip the T
	if (c != 'T') { return false; }
	
	s >> hour;
	c = s.get(); // skip the :
	if (c != ':') { return false; }
	s >> min;
	c = s.get(); // skip the :
	if (c != ':') { return false; }
	s >> sec;

	F64 seconds_since_epoch = 0.0;
	if (!fromCivil(year, month, day, hour, min, sec, seconds_since_epoch))
	{
		return false;
	}
	
	// check for fractional
	c = s.peek();
	if(c == '.')
	{
        F64 fractional = 0.0;
		s >> fractional;
		seconds_since_epoch += fractional;
	}

	c = s.peek(); // check for offset
	if (c == '+' || c == '-')
	{
		S32 offset_sign = (c == '+') ? 1 : -1;
		S32 offset_hours = 0;
		S32 offset_minutes = 0;
		S32 offset_in_seconds = 0;

		s >> offset_hours;

		c = s.get(); // skip the colon a get the minutes if there are any
		if (c == ':')
		{		
			s >> offset_minutes;
		}
		
		offset_in_seconds =  (offset_hours * 60 + offset_sign * offset_minutes) * 60;
		seconds_since_epoch -= offset_in_seconds;
	}
	else if (c != 'Z') { return false; } // skip the Z

	mSecondsSinceEpoch = seconds_since_epoch;
	return true;
}

bool LLDate::fromYMDHMS(S32 year, S32 month, S32 day, S32 hour, S32 min, S32 sec)
{
	F64 seconds = 0.0;
	if (!fromCivil(year, month, day, hour, min, sec, seconds))
	{
		return false;
	}
	
	mSecondsSinceEpoch = seconds;

	return true;
}

F64 LLDate::secondsSinceEpoch() const
{
	return mSecondsSinceEpoch;
}

void LLDate::secondsSinceEpoch(F64 seconds)
{
	mSecondsSinceEpoch = seconds;
}

/* static */ LLDate LLDate::now()
{
	// time() returns seconds, we want fractions of a second, which LLTimer provides --RN
	return LLDate(LLTimer::getTotalSeconds());
}

bool LLDate::operator<(const LLDate& rhs) const
{
    return mSecondsSinceEpoch < rhs.mSecondsSinceEpoch;
}

std::ostream& operator<<(std::ostream& s, const LLDate& date)
{
	date.toStream(s);
	return s;
}

std::istream& operator>>(std::istream& s, LLDate& date)
{
	date.fromStream(s);
	return s;
}

