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

/** @file uise/desktop/src/chatclipboard.cpp
*
*  Defines the clipboard payload of copied chat text.
*
*/

/****************************************************************************/

#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>

#include <uise/desktop/utils/chatclipboard.hpp>

UISE_DESKTOP_NAMESPACE_BEGIN

namespace {

const QString MarkdownMimeType=QStringLiteral("text/markdown");

QStringList& autoLinkSchemes()
{
    static QStringList schemes;
    return schemes;
}

} // anonymous namespace

//--------------------------------------------------------------------------

QString chatMarkdownMimeType()
{
    return QStringLiteral("application/x-uise-chat-markdown");
}

//--------------------------------------------------------------------------

QMimeData* makeChatTextMimeData(const ChatClipboardText& text)
{
    auto* mime=new QMimeData();
    if (!text.markdown.isEmpty())
    {
        const auto markdown=text.markdown.toUtf8();
        mime->setData(chatMarkdownMimeType(),markdown);
        mime->setData(MarkdownMimeType,markdown);
        if (!text.html.isEmpty())
        {
            mime->setHtml(text.html);
        }
    }
    mime->setText(text.plain);
    return mime;
}

//--------------------------------------------------------------------------

QString chatMarkdownFromMimeData(const QMimeData* mimeData)
{
    if (mimeData==nullptr || !mimeData->hasFormat(chatMarkdownMimeType()))
    {
        return QString{};
    }
    return QString::fromUtf8(mimeData->data(chatMarkdownMimeType()));
}

//--------------------------------------------------------------------------

void copyChatTextToClipboard(const ChatClipboardText& text)
{
    if (text.plain.isEmpty())
    {
        return;
    }
    if (auto* clipboard=QGuiApplication::clipboard())
    {
        clipboard->setMimeData(makeChatTextMimeData(text));
    }
}

//--------------------------------------------------------------------------

QString escapeMarkdownText(const QString& text)
{
    static const QString Inline=QStringLiteral("\\`*_[]<>~|");

    QString result;
    result.reserve(text.size()*2);

    bool lineStart=true;
    bool leadingNumber=false;
    for (qsizetype i=0;i<text.size();++i)
    {
        const auto ch=text.at(i);
        bool escape=Inline.contains(ch);

        // block markers count only at the start of a line
        if (lineStart && (ch==QLatin1Char('#') || ch==QLatin1Char('-')
                          || ch==QLatin1Char('+') || ch==QLatin1Char('=')))
        {
            escape=true;
        }
        // "1." and "1)" open an ordered list
        if (leadingNumber && (ch==QLatin1Char('.') || ch==QLatin1Char(')')))
        {
            escape=true;
        }

        if (escape)
        {
            result+=QLatin1Char('\\');
        }
        result+=ch;

        leadingNumber=ch.isDigit() && (lineStart || leadingNumber);
        lineStart=ch==QLatin1Char('\n') || (lineStart && ch.isSpace());
    }

    return result;
}

//--------------------------------------------------------------------------

QString plainTextToClipboardHtml(const QString& text)
{
    auto html=text.toHtmlEscaped();
    html.replace(QLatin1Char('\n'),QStringLiteral("<br/>"));
    return QStringLiteral("<p>")+html+QStringLiteral("</p>");
}

//--------------------------------------------------------------------------

ChatClipboardText joinChatClipboardText(const std::vector<ChatClipboardText>& parts)
{
    bool formatted=false;
    for (const auto& part : parts)
    {
        formatted=formatted || !part.markdown.isEmpty();
    }

    QStringList plain;
    QStringList markdown;
    QString html;
    for (const auto& part : parts)
    {
        if (part.plain.isEmpty())
        {
            continue;
        }
        plain.append(part.plain);
        if (formatted)
        {
            markdown.append(part.markdown.isEmpty() ? escapeMarkdownText(part.plain) : part.markdown);
            html+=part.html.isEmpty() ? plainTextToClipboardHtml(part.plain) : part.html;
        }
    }

    ChatClipboardText result;
    result.plain=plain.join(QLatin1Char('\n'));
    // a blank line: after a single newline a paragraph would continue the previous list item or quote
    result.markdown=markdown.join(QStringLiteral("\n\n"));
    result.html=html;
    return result;
}

//--------------------------------------------------------------------------

void setChatClipboardAutoLinkSchemes(const QStringList& schemes)
{
    autoLinkSchemes()=schemes;
}

//--------------------------------------------------------------------------

QStringList chatClipboardAutoLinkSchemes()
{
    return autoLinkSchemes();
}

//--------------------------------------------------------------------------

UISE_DESKTOP_NAMESPACE_END
