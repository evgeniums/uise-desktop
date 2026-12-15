/*
    Copyright (c) 2024 - current, Evgeny Sidorov (decfile.com), All rights reserved.

    {{LICENSE}}
*/

/****************************************************************************/
/*

*/
/** @file uise/desktop/chatsectiondates.hpp
  *
  * Where the date separators of a chat view stand, and which date each row belongs to.
  * Pure and header-only, so that the rule is tested without a window (test/chatmessagesview).
  */

/****************************************************************************/

#ifndef UISEDESKTOPCHATSECTIONDATES_HPP
#define UISEDESKTOPCHATSECTIONDATES_HPP

#include <cstddef>
#include <vector>

#include <QDate>

namespace uise {

/**
 * @brief The date section of one row of a chat view.
 */
struct ChatSectionDate
{
    //! The date of the section the row belongs to: the later of its own date and the section of the row above.
    QDate date;

    //! A date separator stands above the row.
    bool separator=false;

    //! The separator names the year (the date is not in the current year, or the year changed from the row above).
    bool withYear=false;
};

/**
 * @brief The date sections of the rows of a chat view, in the order the rows are shown.
 *
 * The rows are ordered by the sort value (a clock of the device), and their dates come from the server. Around midnight, or with a
 * clock that is off, the two disagree: an outgoing row can carry yesterday's date and be shown between two rows of today. A
 * separator on every change of the raw date would read Yesterday, Today, Yesterday, Today. Here the dates never go back instead: a
 * row belongs to the later of its own date and the section of the row above, and a separator stands only where the section moves
 * forward. A row of an earlier date joins the section it is in and keeps its own time on the bubble.
 *
 * The first row has a separator only when it is known to be the first message of the chat (`startReached`): older rows may still
 * come, and they could share its date. A row with no valid date joins the section of the row above (the first one then has none).
 *
 * @param count Number of rows.
 * @param dateAt Callable `dateAt(i)` returning the QDate of the row i, in the order the rows are shown.
 * @param startReached The first row is the first message of the chat.
 * @param today The current date, for the year of the first row.
 */
template <typename AtT>
std::vector<ChatSectionDate> chatSectionDates(size_t count, const AtT& dateAt, bool startReached, const QDate& today)
{
    std::vector<ChatSectionDate> result;
    result.reserve(count);

    for (size_t i=0;i<count;i++)
    {
        const QDate own=dateAt(i);
        ChatSectionDate section;

        if (i==0)
        {
            section.date=own;
            section.separator=startReached && own.isValid();
            section.withYear=own.isValid() && own.year()!=today.year();
        }
        else
        {
            const QDate& previous=result[i-1].date;
            if (!own.isValid() || !previous.isValid() || !(previous<own))
            {
                // same day, an earlier day (the dates never go back) or a date that cannot be told
                section.date=previous.isValid() ? previous : own;
                section.separator=!previous.isValid() && own.isValid();
                section.withYear=section.separator && own.year()!=today.year();
            }
            else
            {
                section.date=own;
                section.separator=true;
                section.withYear=own.year()!=previous.year();
            }
        }

        result.push_back(section);
    }

    return result;
}

} // namespace uise

#endif // UISEDESKTOPCHATSECTIONDATES_HPP
