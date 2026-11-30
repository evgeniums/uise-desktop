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

/** @file uise/desktop/utils/chatclipboard.hpp
*
*  Declares the clipboard payload of copied chat text: plain text for every target, plus the
*  markdown source and HTML for the targets that can keep formatting.
*
*/

/****************************************************************************/

#ifndef UISE_DESKTOP_CHATCLIPBOARD_HPP
#define UISE_DESKTOP_CHATCLIPBOARD_HPP

#include <vector>

#include <QString>
#include <QStringList>

#include <uise/desktop/uisedesktop.hpp>

class QMimeData;

UISE_DESKTOP_NAMESPACE_BEGIN

//! A piece of copied chat text in every flavour it is put on the clipboard in.
struct ChatClipboardText
{
    //! The text as a reader sees it, without any markup.
    QString plain;

    //! Markdown source; empty if the text carries no formatting.
    QString markdown;

    //! HTML for other applications; empty if the text carries no formatting.
    QString html;
};

/**
 * @brief Private MIME type of the markdown flavour, the one MessageEditor pastes from.
 *
 * Not "text/markdown": other applications put that on the clipboard too, wrapped at 80 columns,
 * and a chat renderer reads those wraps as line breaks.
 */
UISE_DESKTOP_EXPORT QString chatMarkdownMimeType();

/**
 * @brief Build clipboard data for copied chat text.
 * @return A new object owned by the caller (QClipboard::setMimeData() takes ownership). Only
 *  text/plain is set if text.markdown is empty.
 */
UISE_DESKTOP_EXPORT QMimeData* makeChatTextMimeData(const ChatClipboardText& text);

//! Markdown flavour of data made by makeChatTextMimeData(), or an empty string.
UISE_DESKTOP_EXPORT QString chatMarkdownFromMimeData(const QMimeData* mimeData);

//! Put copied chat text on the system clipboard. Does nothing if text.plain is empty.
UISE_DESKTOP_EXPORT void copyChatTextToClipboard(const ChatClipboardText& text);

//! Backslash-escape text so that markdown shows it as it is.
UISE_DESKTOP_EXPORT QString escapeMarkdownText(const QString& text);

//! HTML of text that carries no formatting.
UISE_DESKTOP_EXPORT QString plainTextToClipboardHtml(const QString& text);

/**
 * @brief Join several pieces into one, in order; pieces with empty plain text are skipped.
 *
 * The result has markdown and HTML if at least one piece has markdown. The other pieces
 * contribute their plain text, escaped.
 */
UISE_DESKTOP_EXPORT ChatClipboardText joinChatClipboardText(const std::vector<ChatClipboardText>& parts);

/**
 * @brief Schemes of the links a host's renderer adds on its own (a hashtag link, say).
 *
 * Such a link is not part of the text's source, so a copied selection holds its text only.
 * Application-wide; set once by the host.
 */
UISE_DESKTOP_EXPORT void setChatClipboardAutoLinkSchemes(const QStringList& schemes);
UISE_DESKTOP_EXPORT QStringList chatClipboardAutoLinkSchemes();

UISE_DESKTOP_NAMESPACE_END

#endif // UISE_DESKTOP_CHATCLIPBOARD_HPP
