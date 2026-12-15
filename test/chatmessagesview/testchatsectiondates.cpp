/**
@copyright Evgeny Sidorov 2026

This software is dual-licensed. Choose the appropriate license for your project.

1. The GNU GENERAL PUBLIC LICENSE, Version 3.0
     (see accompanying file [LICENSE-GPLv3.md](LICENSE-GPLv3.md) or copy at https://www.gnu.org/licenses/gpl-3.0.txt)

2. The GNU LESSER GENERAL PUBLIC LICENSE, Version 3.0
     (see accompanying file [LICENSE-LGPLv3.md](LICENSE-LGPLv3.md) or copy at https://www.gnu.org/licenses/lgpl-3.0.txt).

You may select, at your option, one of the above-listed licenses.

*/

/****************************************************************************/

/** @file uise/test/chatmessagesview/testchatsectiondates.cpp
*
*  Test of chatSectionDates(): where the date separators of a chat view stand when the order of the rows and the dates of the
*  messages disagree (around midnight).
*
*/

/****************************************************************************/

#include <vector>

#include <boost/test/unit_test.hpp>

#include <uise/desktop/chatsectiondates.hpp>

namespace {

const QDate Yesterday{2026,12,14};
const QDate Today{2026,12,15};
const QDate Tomorrow{2026,12,16};

std::vector<uise::ChatSectionDate> sections(const std::vector<QDate>& rows, bool startReached=true, const QDate& today=Today)
{
    return uise::chatSectionDates(
        rows.size(),
        [&rows](size_t i)
        {
            return rows[i];
        },
        startReached,
        today
    );
}

std::vector<bool> separators(const std::vector<uise::ChatSectionDate>& result)
{
    std::vector<bool> r;
    for (const auto& item : result)
    {
        r.push_back(item.separator);
    }
    return r;
}

}

BOOST_AUTO_TEST_SUITE(TestChatSectionDates)

BOOST_AUTO_TEST_CASE(NoRows)
{
    BOOST_CHECK(sections({}).empty());
}

BOOST_AUTO_TEST_CASE(OrdinaryDayChangesAreUnchanged)
{
    const auto r=sections({Yesterday,Yesterday,Today,Today,Tomorrow});
    BOOST_CHECK((separators(r)==std::vector<bool>{true,false,true,false,true}));
    BOOST_CHECK(r[2].date==Today);
    BOOST_CHECK(r[4].date==Tomorrow);
}

BOOST_AUTO_TEST_CASE(AMessageOfAnEarlierDateInsideALaterSectionGetsNoSeparator)
{
    // outgoing (device clock) shows yesterday's date, the incoming one that follows today's, and so on around midnight
    const auto r=sections({Yesterday,Today,Yesterday,Today,Yesterday,Today});
    BOOST_CHECK((separators(r)==std::vector<bool>{true,true,false,false,false,false}));
    for (size_t i=1;i<r.size();i++)
    {
        BOOST_CHECK(r[i].date==Today);
    }
}

BOOST_AUTO_TEST_CASE(TheSectionNeverGoesBack)
{
    const auto r=sections({Today,Yesterday,Yesterday,Today,Tomorrow,Today});
    BOOST_CHECK((separators(r)==std::vector<bool>{true,false,false,false,true,false}));
    BOOST_CHECK(r[5].date==Tomorrow);
}

BOOST_AUTO_TEST_CASE(TheFirstRowHasNoSeparatorUntilTheStartIsReached)
{
    const auto r=sections({Yesterday,Today},false);
    BOOST_CHECK((separators(r)==std::vector<bool>{false,true}));
    BOOST_CHECK(r[0].date==Yesterday);
}

BOOST_AUTO_TEST_CASE(OneDayOnlyHasOneSeparator)
{
    const auto r=sections({Today,Today,Today});
    BOOST_CHECK((separators(r)==std::vector<bool>{true,false,false}));
}

BOOST_AUTO_TEST_CASE(TheYearIsNamedWhenItIsNotTheCurrentOne)
{
    const QDate lastYear{2025,12,30};
    const QDate newYear{2026,1,2};

    auto r=sections({lastYear,lastYear,newYear,Today});
    BOOST_CHECK((separators(r)==std::vector<bool>{true,false,true,true}));
    // the first row: not the current year; then the year changes from the row above; then it does not
    BOOST_CHECK(r[0].withYear);
    BOOST_CHECK(r[2].withYear);
    BOOST_CHECK(!r[3].withYear);

    // the year changes at midnight of the New Year, with the late row of the old year inside the new section
    r=sections({QDate{2026,12,31},QDate{2027,1,1},QDate{2026,12,31}},true,QDate{2027,1,1});
    BOOST_CHECK((separators(r)==std::vector<bool>{true,true,false}));
    BOOST_CHECK(r[0].withYear);
    BOOST_CHECK(r[1].withYear);
}

BOOST_AUTO_TEST_CASE(ARowWithoutADateJoinsTheRowAbove)
{
    auto r=sections({Yesterday,QDate{},Today});
    BOOST_CHECK((separators(r)==std::vector<bool>{true,false,true}));
    BOOST_CHECK(r[1].date==Yesterday);

    // no date on the first row, then the first valid one starts a section
    r=sections({QDate{},Today});
    BOOST_CHECK((separators(r)==std::vector<bool>{false,true}));
    BOOST_CHECK(r[1].date==Today);
}

BOOST_AUTO_TEST_SUITE_END()
