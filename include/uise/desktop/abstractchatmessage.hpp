/**
@copyright Evgeny Sidorov 2021

This software is dual-licensed. Choose the appropriate license for your project.

1. The GNU GENERAL PUBLIC LICENSE, Version 3.0
     (see accompanying file [LICENSE-GPLv3.md](LICENSE-GPLv3.md) or copy at https://www.gnu.org/licenses/gpl-3.0.txt)
    
2. The GNU LESSER GENERAL PUBLIC LICENSE, Version 3.0
     (see accompanying file [LICENSE-LGPLv3.md](LICENSE-LGPLv3.md) or copy at https://www.gnu.org/licenses/lgpl-3.0.txt).

You may select, at your option, one of the above-listed licenses.

*/

/****************************************************************************/

/** @file uise/desktop/abstractchatmessage.hpp
*
*  Declares AbstractChatMessage.
*
*/

/****************************************************************************/

#ifndef UISE_DESKTOP_ABSTRACTCHATMESSAGE_HPP
#define UISE_DESKTOP_ABSTRACTCHATMESSAGE_HPP

#include <limits>
#include <functional>

#include <QPointer>
#include <QDateTime>
#include <QColor>
#include <QUrl>
#include <QPoint>
#include <QUuid>
#include <QLayout> // relayoutSections() below calls layout()->invalidate() inline -- QWidget
                   // itself only forward-declares QLayout, so this header needs the full type.

#include <uise/desktop/uisedesktop.hpp>
#include <uise/desktop/utils/chatclipboard.hpp>
#include <uise/desktop/utils/destroywidget.hpp>
#include <uise/desktop/svgicon.hpp>
#include <uise/desktop/avatar.hpp>
#include <uise/desktop/frame.hpp>
#include <uise/desktop/utils/withpathandsize.hpp>
#include <uise/desktop/replypreviewdata.hpp>
#include <uise/desktop/abstractmessageeditor.hpp> // TextFormat, shared with loadText()/setComment()
#include <uise/desktop/chatreaction.hpp> // ChatReactions, used by AbstractChatMessageReactions

class QVariantAnimation;

// Written as the literal namespace, not the UISE_DESKTOP_NAMESPACE_BEGIN macro: lupdate cannot expand a macro-opened
// namespace, so it records tr() calls in this file under an unqualified context that does not
// match what moc (a real preprocessor) resolves at runtime -- translations for every string here
// would silently stay in English. Do not revert to the macro form. See task-localization-framework.md.
namespace uise {

class AvatarWidget;
class SingleShotTimer;

class AbstractChatMessage;

class UISE_DESKTOP_EXPORT AbstractChatMessageChild : public WidgetQFrame
{
    Q_OBJECT

    public:

        using WidgetQFrame::WidgetQFrame;

        inline void setChatMessage(AbstractChatMessage* chatMessage);

        AbstractChatMessage* chatMessage() const noexcept
        {
            return m_chatMessage;
        }

        virtual void clearContentSelection() {}

    protected:

        virtual void updateChatMessage() {}

    private:

        AbstractChatMessage* m_chatMessage=nullptr;
};

class UISE_DESKTOP_EXPORT AbstractChatSeparatorSection : public AbstractChatMessageChild
{
    Q_OBJECT

    public:

        constexpr static const char* TypeDate="date";
        constexpr static const char* TypeFolder="folder";
        constexpr static const char* TypeUnreadMessages="unread";
        //! The edge of the part of the history this device holds: "Load earlier messages", its loading and failed
        //! states (chatmessagesview.hpp, ChatMessagesView::setTopBoundary()). Above the date pill of its message.
        constexpr static const char* TypeBoundary="boundary";
        //! The history floor of the chat: the messages before the device had a key are not here and never will be
        //! (chatmessagesview.hpp, ChatMessagesView::setHistoryFloor()). Above the date pill of its message, not clickable.
        constexpr static const char* TypeFloor="floor";
        //! The message itself is an informational line (e.g. "Alice joined the chat"), shown as
        //! this centred section while the message's own content is hidden. Kept as the LAST
        //! section, directly above where the content would be.
        constexpr static const char* TypeInfo="info";

        using AbstractChatMessageChild::AbstractChatMessageChild;

        virtual void setHLineVisible(bool enable) =0;
        virtual bool isHLineVisible() const=0;

        virtual void setText(const QString& text) =0;
        virtual QString text() const =0;

        virtual void setIconPath(WithPath path) =0;
        virtual WithPath iconPath() const =0;

        virtual void setIconSource(std::shared_ptr<AvatarSource> avatarSource) =0;
        virtual std::shared_ptr<AvatarSource> iconSource() const =0;

        virtual void setTailIcon(std::shared_ptr<SvgIcon> icon) =0;
        virtual std::shared_ptr<SvgIcon> tailIcon() const =0;

        virtual void setClickable(bool enable) =0;
        virtual bool isClickable() const=0;

        //! Widget that actually receives the click -- the visible pill, not the full-width
        //! section. Used to anchor a popup at the pill's own geometry (e.g. a calendar dialog
        //! opened from a date separator). Default is the section itself, so an implementation
        //! with no separate inner widget needs no override.
        virtual QWidget* clickableWidget()
        {
            return this;
        }

        void setType(QString type)
        {            
            setProperty("separator_type",type);
            m_type=std::move(type);
        }

        const QString& type() const
        {
            return m_type;
        }

    signals:

        void clicked();

    private:

        QString m_type;
};

class UISE_DESKTOP_EXPORT AbstractChatSeparator : public AbstractChatMessageChild
{
    Q_OBJECT

    public:

        using AbstractChatMessageChild::AbstractChatMessageChild;

        void insertSection(AbstractChatSeparatorSection* section, int index=-1)
        {
            if (index>=0 && index<static_cast<int>(m_sections.size()))
            {
                auto pos=m_sections.begin()+index;
                m_sections.emplace(pos,section);
            }
            else
            {
                m_sections.emplace_back(section);
            }
            section->setChatMessage(chatMessage());
            doInsertSection(section,index);
        }

        void appendSection(AbstractChatSeparatorSection* section)
        {
            insertSection(section);
        }

        AbstractChatSeparatorSection* section(int index) const
        {
            if (index<0 || index>=static_cast<int>(m_sections.size()))
            {
                return nullptr;
            }

            return m_sections.at(index);
        }

        size_t sectionCount() const noexcept
        {
            return m_sections.size();
        }

        AbstractChatSeparatorSection* section(const QString& type) const
        {
            for (const auto& section : m_sections)
            {
                if (section->type()==type)
                {
                    return section;
                }
            }
            return nullptr;
        }

        //! Index of the first section of the type, -1 when there is none.
        int sectionIndex(const QString& type) const
        {
            for (size_t i=0;i<m_sections.size();i++)
            {
                if (m_sections[i] && m_sections[i]->type()==type)
                {
                    return static_cast<int>(i);
                }
            }
            return -1;
        }

    protected:

        virtual void doInsertSection(AbstractChatSeparatorSection* section, int index) =0;

    private:

        std::vector<QPointer<AbstractChatSeparatorSection>> m_sections;
};

class AbstractChatMessageContent;

class UISE_DESKTOP_EXPORT ChatMessageContentSection : public AbstractChatMessageChild
{
    Q_OBJECT

    public:

        using AbstractChatMessageChild::AbstractChatMessageChild;

        void setChatContent(AbstractChatMessageContent* chatContent)
        {
            m_content=chatContent;
        }

        AbstractChatMessageContent* chatContent() const noexcept
        {
            return m_content;
        }

        virtual int bubbleWidthHint(int /*forMaxWidth*/)
        {
            return sizeHint().width();
        }

        virtual void updateMaximumBubbleWidth()
        {
            updateGeometry();
        }

        //! Rect of the last rendered line of text in this section, in the SECTION's own
        //! coordinates -- the point after which the bubble's bottom row (time/status) may be
        //! tucked into the trailing blank space instead of getting a full-width row of its own.
        //! An invalid/null rect means this section has no such trailing line to overlay onto (a
        //! caption-less file/image body, an empty comment, or RTL text -- see
        //! ChatMessageTextBrowser::lastLineRect()'s own doc comment for the RTL exclusion) and so
        //! the bottom must fall back to its own row. Only meaningful immediately after this
        //! section's own bubbleWidthHint() has laid its content out for the CURRENT negotiation
        //! pass -- see AbstractChatMessageContent::evaluateInlineBottom().
        virtual QRect lastTextLineRect() const
        {
            return QRect{};
        }

        //! Width ceiling this section's own bubbleWidthHint() will never exceed, REGARDLESS of
        //! forMaxWidth -- e.g. a text body's own qproperty-maxBubbleWidth cap, independent of
        //! (and typically much smaller than) the negotiation's own budget. The default -- no cap
        //! of its own, INT_MAX -- is correct for a section with no such property (an image
        //! album, which SHOULD be free to use the full negotiation width).
        //!
        //! Consulted by AbstractChatMessageContent::evaluateInlineBottom() so widening the
        //! bubble to seat the bottom row inline can never push a section past whatever it would
        //! ALREADY be capped to if its own content needed to wrap instead -- without this, a
        //! short single-line message could be pushed wider than that SAME text would ever be
        //! allowed to grow, once wrapping made the cap visible (see ChatMessageText's override).
        virtual int ownWidthCeiling() const
        {
            return std::numeric_limits<int>::max();
        }

        //! Whether lastTextLineRect(), if valid, may host the bottom row INLINE (overlaid onto
        //! its trailing blank space) when it fits -- true by default, matching how a text body's
        //! last line has always been used. A section overriding this to false still contributes
        //! its lastTextLineRect() as a measurement anchor (AbstractChatMessageContent::
        //! setMaximumBubbleWidth() still reads its bottom edge to size the dead space above the
        //! row), it only refuses to have the row overlaid ON it -- e.g. a voice/invitation card's
        //! trailing line, which is meant to stay fully visible, not partially hidden behind the
        //! time/status chip.
        virtual bool allowsInlineBottom() const
        {
            return true;
        }

        virtual void setSelected(bool /*enable*/) {}
        virtual void setSent(bool /*enable*/) {}

    private:

        AbstractChatMessageContent* m_content=nullptr;        
};

/**
 * @brief Section shown above every other bubble header content, naming the message's sender
 *  ("Alice", not "Forwarded from Alice") -- group chats only, task-basic-group-chats-plan.md
 *  Stage 8.
 *
 * A genuine 7th AbstractChatMessageContent slot, attached BEFORE AbstractChatMessageHeader in
 * both rebuildSections() and updateWidgets() so a forwarded message in a group chat shows the
 * sender line first and "Forwarded from <original author>" below it -- two differently
 * formatted sections, not one merged line, so a forward's chain of authorship stays
 * unambiguous. See ChatMessageSenderHeader (chatmessagesenderheader.hpp) for the concrete
 * implementation and its own QSS type selector, independent of ChatMessageForwardHeader's.
 */
class UISE_DESKTOP_EXPORT AbstractChatMessageSenderHeader : public ChatMessageContentSection
{
    Q_OBJECT

    public:

        using ChatMessageContentSection::ChatMessageContentSection;

        //! Empty renders nothing (isEmpty()-style: a section with no title makes no sense to
        //! show at all). Re-settable at any time on a live widget -- the sender's title is
        //! typically resolved asynchronously after the bubble is already on screen, the same
        //! late-arrival contract as AbstractChatMessage::setAvatarName().
        virtual void setSenderTitle(QString title) =0;
        virtual QString senderTitle() const =0;

        /**
         * @brief Stable key (typically the sender's uid hash) the title's colour is derived from.
         *
         * An implementation that colours titles picks a colour from the ColorPaletteNames::ChatSenderTitle
         * palette by this key, so the same sender is always the same colour. An empty key, or an
         * application whose style defines no such palette, means "no per-sender colour" -- the
         * implementation falls back to its plain QSS colour. Not pure: an implementation that does
         * not colour its title simply ignores it. Re-settable at any time, like setSenderTitle().
         */
        virtual void setSenderColorKey(QString /*key*/) {}

    signals:

        //! The sender name was clicked -- a host typically opens that sender's character/member
        //! info, the same affordance as AbstractChatMessage::avatarClicked().
        void clicked();
};

//! Hosts whatever sits at the top of the bubble, below AbstractChatMessageSenderHeader --
//! currently ChatMessageForwardHeader ("Forwarded from <author>", see
//! chatmessageforwardheader.hpp). Deliberately kept a SEPARATE slot from
//! AbstractChatMessageSenderHeader (task-basic-group-chats-plan.md Stage 8's decision, having
//! weighed extending this section instead): a forwarded message's sender name and its original
//! author are two different pieces of information, each with its own formatting, and merging
//! them into one line would make the sender name read as if it were the original author (or
//! vice versa) whenever both are shown at once.
class UISE_DESKTOP_EXPORT AbstractChatMessageHeader : public ChatMessageContentSection
{
    Q_OBJECT

    public:

        using ChatMessageContentSection::ChatMessageContentSection;
};

class AbstractReplyPreview;

/**
 * @brief Section shown between the bubble header and the bubble body, previewing the message
 *  this message is a reply to.
 *
 * One of AbstractChatMessageContent's 5 slots, deliberately kept separate from
 * AbstractChatMessageHeader -- this section gets its own QSS type selector plus its own
 * setSelected()/setSent() forwarding, independent of the header's.
 * Decoration is entirely QSS-driven -- see replypreview.qss for the vertical accent bar +
 * tinted background convention.
 */
class UISE_DESKTOP_EXPORT AbstractChatMessageReply : public ChatMessageContentSection
{
    Q_OBJECT

    public:

        using ChatMessageContentSection::ChatMessageContentSection;

        virtual void setReplyData(ReplyPreviewData data) =0;
        virtual const ReplyPreviewData& replyData() const =0;

        /**
         * @brief The shared AbstractReplyPreview block hosted by this section -- the same
         *  block reused by AbstractReplyBar and AbstractReplyDialog.
         *
         * Exposed for per-instance tuning (textTrimLength()/maxWidthHint()) that QSS alone
         * cannot express; most callers never need this, setReplyData() is enough.
         */
        virtual AbstractReplyPreview* preview() const =0;

        //! Convenience equivalent to replyData().isDeleted()/ReplyPreviewData::setDeleted() --
        //! see that setter's own docs for what this changes in the rendered block.
        virtual void setOriginalDeleted(bool enable) =0;
        virtual bool isOriginalDeleted() const =0;

    signals:

        //! The user clicked this section -- a host typically scrolls/jumps to the original
        //! message ("Show in chat"). Forwarded from preview()'s own
        //! AbstractReplyPreview::clicked().
        void clicked();
};

/**
 * @brief Section shown between the bubble body and the bubble bottom, carrying the forwarding
 *  sender's own comments on a forwarded message ("cited and quoted" form, see
 *  tasks/task-message-forwarding.md).
 *
 * A genuine 5th AbstractChatMessageContent slot, deliberately kept as a sibling of
 * AbstractChatMessageBody rather than a subclass of it -- a subclass would implicitly convert
 * to setWidgets()'s `body` parameter, a silent mis-wiring footgun. Duplicates
 * AbstractChatMessageBody's selection quartet (selectedText()/hasSelectableText()/
 * setCopyable()/selectText()) and its selectionChanged() signal rather than inheriting them,
 * for the same reason.
 */
class UISE_DESKTOP_EXPORT AbstractChatMessageComment : public ChatMessageContentSection
{
    Q_OBJECT

    public:

        using ChatMessageContentSection::ChatMessageContentSection;

        virtual void setComment(const QString& text, TextFormat format=TextFormat::Markdown) =0;
        virtual void clearComment() =0;
        virtual QString comment() const =0;

        virtual QString selectedText() const {return QString{};}

        //! See AbstractChatMessageBody::hasSelectableText() -- same contract, applied to this
        //! section's own embedded text instead of a body's.
        virtual bool hasSelectableText() const {return false;}

        //! See AbstractChatMessageBody::setCopyable().
        virtual void setCopyable(bool enable) {std::ignore=enable;}

        //! See AbstractChatMessageBody::setOwnContextMenuEnabled().
        virtual void setOwnContextMenuEnabled(bool enable) {std::ignore=enable;}

        //! See AbstractChatMessageBody::selectText().
        virtual void selectText(const QString& /*text*/, int /*hintOffset*/=-1) {}

        //! See AbstractChatMessageBody::selectionStart().
        virtual int selectionStart() const {return -1;}

        //! See AbstractChatMessageBody::highlightText().
        virtual bool highlightText(const QString& /*text*/, int /*hintOffset*/=-1) {return false;}

        //! See AbstractChatMessageBody::setTextHighlightFactor().
        virtual void setTextHighlightFactor(qreal /*factor*/) {}

        //! See AbstractChatMessageBody::textRect().
        virtual QRect textRect(const QString& /*text*/, int /*hintOffset*/=-1) const {return QRect{};}

        //! See AbstractChatMessageBody::linkAt().
        virtual QString linkAt(const QPoint& /*pos*/) const {return QString{};}

        //! See AbstractChatMessageBody::setMarkdownSource().
        virtual void setMarkdownSource(bool /*enable*/) {}

        //! See AbstractChatMessageBody::selectedClipboardText().
        virtual ChatClipboardText selectedClipboardText() const {return ChatClipboardText{selectedText(),{},{}};}

    signals:

        //! See AbstractChatMessageBody::selectionChanged().
        void selectionChanged();

        //! See AbstractChatMessageBody::linkActivated().
        void linkActivated(const QUrl& url);
};

class UISE_DESKTOP_EXPORT AbstractChatMessageBody : public ChatMessageContentSection
{
    Q_OBJECT

    public:

        using ChatMessageContentSection::ChatMessageContentSection;

        virtual QString selectedText() const {return QString{};}

        //! Check whether this body currently holds any text a user could select (and so quote
        //! via AbstractReplyDialog's "Quote selected" -- see ReplyDialog::updateCommentVisibility(),
        //! which uses this to decide whether the "you can select a part of the text" comment
        //! makes sense to show at all). False by default -- a body with no text at all
        //! (ChatMessageCall, whose selectedText() returns a synthesized summary purely for Copy's
        //! benefit) never overrides this. A text body overrides it based on whatever content it
        //! currently holds; ChatMessageFiles/ChatMessageImages forward to their optional embedded
        //! comment (a ChatMessageText), answering false when they carry none.
        virtual bool hasSelectableText() const {return false;}

        /**
         * @brief Make this body's text focusable and enable its standard text-edit context
         *  menu (Copy, Select All) plus the Ctrl+C/Cmd+C shortcut.
         * @param enable Off by default (see ChatMessageText's own ctor): the live chat page
         *  handles its own selection-mode gesture and right-click menu instead, and a focusable
         *  text body there would steal keyboard focus from the message editor. A host showing a
         *  message OUTSIDE that context (e.g. AbstractReplyDialog's static preview) opts in via
         *  this. No-op for a body with no text at all (ChatMessageCall); ChatMessageFiles/
         *  ChatMessageImages forward to their optional comment, if any.
         */
        virtual void setCopyable(bool enable) {std::ignore=enable;}

        /**
         * @brief Suppress this body's own built-in Copy/Select All context menu.
         * @param enable On by default -- a host showing this body's own message-level context
         *  menu instead (e.g. a static preview bubble embedded in a dialog, which offers its own
         *  reduced "Copy selected text"/"Clear selection" menu) turns this off so the two menus
         *  don't compete over the same right-click. Independent of setCopyable(): with this off,
         *  the body stays focusable/selectable (Ctrl+C still works), it just never pops its own
         *  menu. No-op for a body with no text at all (ChatMessageCall); ChatMessageFiles/
         *  ChatMessageImages forward to their optional comment, if any -- same forwarding pattern
         *  as setCopyable() above.
         */
        virtual void setOwnContextMenuEnabled(bool enable) {std::ignore=enable;}

        /**
         * @brief Select an occurrence of `text` within this body's own content, if any.
         * @param text Text to find and select -- typically a quote already picked once (e.g. a
         *  message context menu's "Quote and reply"), being re-applied to a fresh preview of the
         *  same message (e.g. AbstractReplyDialog's own static bubble) so the dialog opens with
         *  that same fragment already highlighted instead of nothing selected.
         * @param hintOffset Position (as reported by selectionStart()) the quote was originally
         *  picked at, or -1 for none. The search starts there first and, when `text` is not
         *  found at or after it (e.g. the content was edited since), falls back to a search from
         *  the beginning -- so a quote that occurs several times resolves to the intended
         *  occurrence, not always the first.
         *
         * No-op by default -- a body with no selectable content at all (ChatMessageCall) never
         * overrides this; a text body overrides it to search its own rendered plain text.
         * ChatMessageFiles/ChatMessageImages forward to their optional comment, if any. Best-
         * effort: silently does nothing if `text` isn't found (e.g. content changed since the
         * quote was picked) or the body has no comment to search.
         */
        virtual void selectText(const QString& /*text*/, int /*hintOffset*/=-1) {}

        /**
         * @brief Start of the current selection, in this body's own rendered-text positions --
         *  the value to hand back later as selectText()/highlightText()'s `hintOffset`.
         * @return -1 when there is no selection (and by default, for a body with no text).
         *  ChatMessageFiles/ChatMessageImages forward to their optional comment, if any.
         */
        virtual int selectionStart() const {return -1;}

        /**
         * @brief Paint a transient background tint over an occurrence of `text`, WITHOUT touching
         *  the real selection.
         * @param text Text to find, same matching rules and `hintOffset` meaning as selectText().
         * @return Whether an occurrence was found and tinted. False by default -- a body with no
         *  text never overrides this. The tint itself is driven by setTextHighlightFactor().
         */
        virtual bool highlightText(const QString& /*text*/, int /*hintOffset*/=-1) {return false;}

        /**
         * @brief Set the strength of the tint highlightText() placed: 1 is full, 0 removes it.
         * Driven by AbstractChatMessage's own jump-highlight animation, so the tint holds and
         * fades together with the whole-row flash.
         */
        virtual void setTextHighlightFactor(qreal /*factor*/) {}

        /**
         * @brief Where an occurrence of `text` sits inside this body, in THIS widget's own
         *  coordinates -- from the top of its first line to the bottom of its last.
         * @param text Text to find, same matching rules and `hintOffset` meaning as selectText().
         * @return A null QRect when `text` isn't found (and by default, for a body with no text).
         *  Meant for scrolling a long message so the quoted fragment comes into view -- see
         *  AbstractChatMessage::quoteRect(). ChatMessageFiles/ChatMessageImages forward to their
         *  optional comment, translating the rect into their own coordinates.
         */
        virtual QRect textRect(const QString& /*text*/, int /*hintOffset*/=-1) const {return QRect{};}

        /**
         * @brief Href of the hyperlink rendered at widget-local position `pos`, or empty if
         *  there is none there.
         *
         * task-urls-and characters-in-messages.md follow-up: lets a host offer a "Copy Link"
         * action in its OWN context menu (e.g. whitemdesktop's per-message
         * ChatMessage::showMessageContextMenu()) without that host needing to know this is a
         * QTextBrowser-backed widget under the hood -- deliberately a plain query rather than a
         * second context-menu mechanism of this widget's own. No-op by default (ChatMessageCall,
         * which renders no links at all); a text body overrides it against its own rendered
         * anchors, and ChatMessageFiles/ChatMessageImages forward to their optional embedded
         * comment, if any -- same forwarding pattern as hasSelectableText()/setCopyable()/
         * selectText() above.
         */
        virtual QString linkAt(const QPoint& /*pos*/) const {return QString{};}

        /**
         * @brief Id of the per-item child (a file row / an image tile) rendered at widget-local
         *  position `pos`, or a null QUuid if none is there.
         *
         * Same rationale as linkAt() just above: lets a host build its OWN per-item submenu into
         * its message-level context menu (whitemdesktop's ChatMessage::showMessageContextMenu())
         * without knowing this is a ChatMessageFiles/ChatMessageImages under the hood. No-op by
         * default; ChatMessageFiles/ChatMessageImages override it against their own rows/tiles.
         */
        virtual QUuid fileItemAt(const QPoint& /*pos*/) const {return QUuid{};}

        /**
         * @brief Whether this body, ON ITS OWN, would rather be shown with no bubble background
         *  and no minimum bubble width -- e.g. a single image (self-contained artwork already
         *  carrying its own rounded corners) or a text body that is nothing but 1..3 emoji.
         *
         * False by default, so every existing body (files, call, error, invitation) keeps today's
         * opaque bubble unchanged. A true hint is still only advisory: AbstractChatMessageContent
         * combines it with message-level state this body knows nothing about (edited/forwarded/
         * reacted-to/replied-to/selected) before deciding whether the bubble actually goes
         * transparent -- see AbstractChatMessageContent::updateBubbleTransparency().
         */
        virtual bool isBubbleTransparentHint() const {return false;}

        /**
         * @brief Tells this body whether its bubble is ACTUALLY transparent right now, i.e. the
         *  hint above survived the message-level suppression in AbstractChatMessageContent::
         *  updateBubbleTransparency(). Called on every such pass, including ones where nothing
         *  changed, so an implementation must tolerate repeated calls with the same value.
         *  A no-op by default; ChatMessageImages uses it to outline its bare tile.
         */
        virtual void setBubbleTransparent(bool /*enable*/) {}

        //! Say whether the text was rendered from markdown, so that copying a selection of it
        //! keeps the formatting. Call after the text is set. A no-op for a body with no text.
        virtual void setMarkdownSource(bool /*enable*/) {}

        //! selectedText() in every clipboard flavour; plain text only unless the section holds
        //! text rendered from markdown.
        virtual ChatClipboardText selectedClipboardText() const {return ChatClipboardText{selectedText(),{},{}};}

    signals:

        //! Never emitted by the base class -- a body with genuine text selection (e.g.
        //! ChatMessageText, whose underlying QTextEdit already has this exact signal) connects
        //! it here, so a host (e.g. ReplyDialog's Save/"Quote selected" button swap) can react
        //! to selection changes without depending on a concrete body type. ChatMessageFiles/
        //! ChatMessageImages relay it from their optional embedded comment, if any. A body with no
        //! selectable content at all (ChatMessageCall) simply never fires it.
        void selectionChanged();

        //! A hyperlink rendered inside this body's text was clicked (task-urls-and characters-in-
        //! messages.md, Stage 1). Never emitted by the base class -- ChatMessageText relays its
        //! ChatMessageTextBrowser's own anchorClicked() here, exactly like selectionChanged()
        //! above. Activation itself (opening the OS browser, or -- once Stage 3 lands -- routing an
        //! in-app mention scheme) is deliberately NOT decided here; the host owns that policy, see
        //! whitemdesktop's ChatMessages::onLinkActivated().
        void linkActivated(const QUrl& url);
};

/**
 * @brief Reactions section -- the 6th AbstractChatMessageContent slot, between comment() and
 *  bottom() in display order (task-chat-message-reactions.md).
 *
 * A genuine new slot, not a subclass of any existing section, for the same reason
 * AbstractChatMessageComment gives for its own slot: an implicit conversion into a DIFFERENT
 * setWidgets() parameter would be a silent mis-wiring footgun.
 *
 * isEmpty() is the one method every AbstractChatMessageContent host needs beyond the base
 * ChatMessageContentSection interface -- see trailingSection()'s own doc comment for exactly why
 * an ATTACHED-BUT-EMPTY reactions section must behave differently from an attached-but-empty
 * comment (the opposite of AbstractChatMessageComment's own rule).
 */
class UISE_DESKTOP_EXPORT AbstractChatMessageReactions : public ChatMessageContentSection
{
    Q_OBJECT

    public:

        using ChatMessageContentSection::ChatMessageContentSection;

        virtual void setReactions(ChatReactions reactions) =0;
        virtual const ChatReactions& reactions() const =0;

        //! True when reactions() is empty. Consulted by trailingSection() -- unlike
        //! AbstractChatMessageComment, a non-null but EMPTY reactions section must NOT win
        //! trailingSection() (see that method's own doc comment): most messages will carry an
        //! attached-but-empty reactions section, and forcing row-mode bottom placement on every
        //! one of them merely because the slot exists would be a universal, visible regression.
        virtual bool isEmpty() const =0;

        //! Propagated to every chip -- see ChatMessageReactionChip::setInteractive()'s own doc
        //! comment on why a chip must become mouse-transparent rather than merely ignore clicks
        //! while the message is in multi-select mode.
        virtual void setInteractive(bool /*enable*/) {}

        //! Widest width hint among the bubble's other content sections (sender header, forward
        //! header, reply, body, comment -- not the bottom row), set by
        //! AbstractChatMessageContent::updateBubbleWidth() right before it calls
        //! bubbleWidthHint(). An implementation uses it to avoid widening the bubble past its
        //! content -- see ChatMessageReactions::bubbleWidthHint().
        void setContentWidthHint(int value) noexcept
        {
            m_contentWidthHint=value;
        }

        int contentWidthHint() const noexcept
        {
            return m_contentWidthHint;
        }

    signals:

        //! A chip for a reaction the current user does/does not already have was clicked -- see
        //! ChatMessageReactionsRow::toggleRequested()'s own doc comment for currentlyOwn's exact
        //! meaning (the OPTIMISTICALLY rendered state, not necessarily the last-confirmed one).
        void toggleRequested(const QString& reactionId, bool currentlyOwn);

        //! The trailing "..." overflow chip was clicked -- the host is expected to show a
        //! who-reacted-with-what list (task-chat-message-reactions.md's "who-when-read submenu").
        //! `chipGlobalRect` is the chip's rect in global coordinates, to anchor that list at.
        void moreRequested(const QRect& chipGlobalRect);

    private:

        int m_contentWidthHint=0;
};

class UISE_DESKTOP_EXPORT AbstractChatMessageBottom : public ChatMessageContentSection
{
    Q_OBJECT

    Q_PROPERTY(int rowMinWidth READ rowMinWidth WRITE setRowMinWidth)
    Q_PROPERTY(int inlineBottomGap READ inlineBottomGap WRITE setInlineBottomGap)
    Q_PROPERTY(int inlineBottomYOffset READ inlineBottomYOffset WRITE setInlineBottomYOffset)
    Q_PROPERTY(int rowTopGap READ rowTopGap WRITE setRowTopGap)
    Q_PROPERTY(int rowBottomPadding READ rowBottomPadding WRITE setRowBottomPadding)
    Q_PROPERTY(int chipPadding READ chipPadding WRITE setChipPadding)

    public:

        //! Minimum width of this row when it occupies its own full-width line below the body
        //! (the "row" mode). Deliberately NOT a plain QSS min-width: that would also floor the
        //! row's NATURAL size when it is placed manually in "inline" mode (tucked into the
        //! trailing space of the last text line), where QWidget::setGeometry() clamps to
        //! minimumSize() regardless of who is doing the placing. Settable from QSS via
        //! qproperty-rowMinWidth.
        constexpr static const int DefaultRowMinWidth=90;
        //! Horizontal breathing room between the last line's right edge and the inline row, when
        //! inline. Settable from QSS via qproperty-inlineBottomGap.
        constexpr static const int DefaultInlineBottomGap=10;
        //! Vertical nudge applied on top of the inline row's natural bottom-aligned position
        //! (which otherwise sits with its own bottom edge exactly flush with the last text
        //! line's bottom edge -- see ChatMessageContent::positionBottom()). Positive moves the
        //! row DOWN, closer to the bubble's own bottom edge (clamped there either way). Settable
        //! from QSS via qproperty-inlineBottomYOffset.
        constexpr static const int DefaultInlineBottomYOffset=3;
        //! ROW mode only: vertical gap between the trailing text's last line and the top of this
        //! row. Measured from the LAST LINE's own bottom edge, not from the trailing section's
        //! box, so the section's own dead space below that line (QTextDocument's bottom
        //! documentMargin plus descender space) is absorbed rather than added on top -- that dead
        //! space is what used to make the gap above the row far larger than the one below it.
        //! Settable from QSS via qproperty-rowTopGap.
        constexpr static const int DefaultRowTopGap=4;
        //! Space kept BELOW this row, inside the bubble, in BOTH modes -- i.e. the single knob
        //! for how much room is left under the bubble's last visible content. It is what governs
        //! that gap, NOT uise--AbstractChatMessageContent's own bottom padding: that padding is
        //! frequently 0, and inline the row sits inside the trailing text's own dead space, so
        //! the bubble is trimmed to exactly this distance under the row either way (see
        //! AbstractChatMessageContent::setMaximumBubbleWidth()). Note the row's own content
        //! leaves a couple of px between its ink and its box edge, so the gap that reads
        //! visually is slightly larger than this. Settable from QSS via
        //! qproperty-rowBottomPadding.
        constexpr static const int DefaultRowBottomPadding=4;
        //! Padding on all four sides of this row while isChipMode() -- i.e. while the bubble it
        //! sits on is transparent (AbstractChatMessageContent::isBubbleTransparent()) and this
        //! row is painting its OWN small rounded background rather than relying on the bubble's.
        //! Ignored otherwise. Settable from QSS via qproperty-chipPadding.
        constexpr static const int DefaultChipPadding=4;

        using ChatMessageContentSection::ChatMessageContentSection;

        virtual void setSeen(const QString& /*text*/, const QString& /*tooltip*/={}) {}
        virtual void setEdited(const QString& /*text*/, const QString& /*tooltip*/={}) {}
        virtual void setTimeString(const QString& /*time*/, const QString& /*tooltip*/={}) {}
        virtual void setStatusIcon(std::shared_ptr<SvgIcon> /*icon*/ ={}, const QString& /*tooltip*/={}) {}
        //! task-chat-message-bookmark.md: shows (or hides) the bookmark mark of the message -- an outline bookmark glyph placed BEFORE the
        //! "edited" marker. Visible only while `bookmarked`; the tooltip says whose bookmark it is ("for you", "for everyone by X"). The
        //! row's width changes with it, so the implementation renegotiates the bubble like the other setters. Declared AFTER every
        //! other virtual of this class on purpose: a virtual added in the middle shifts the vtable slots of every later one, and a
        //! stale translation unit then calls the wrong method.
        virtual void setBookmarked(bool /*bookmarked*/, const QString& /*tooltip*/={}) {}

        void setRowMinWidth(int width) noexcept
        {
            m_rowMinWidth=width;
        }

        int rowMinWidth() const noexcept
        {
            return m_rowMinWidth;
        }

        void setInlineBottomGap(int gap) noexcept
        {
            m_inlineBottomGap=gap;
        }

        int inlineBottomGap() const noexcept
        {
            return m_inlineBottomGap;
        }

        void setInlineBottomYOffset(int offset) noexcept
        {
            m_inlineBottomYOffset=offset;
        }

        int inlineBottomYOffset() const noexcept
        {
            return m_inlineBottomYOffset;
        }

        void setRowTopGap(int gap) noexcept
        {
            m_rowTopGap=gap;
        }

        int rowTopGap() const noexcept
        {
            return m_rowTopGap;
        }

        void setRowBottomPadding(int padding) noexcept
        {
            m_rowBottomPadding=padding;
        }

        int rowBottomPadding() const noexcept
        {
            return m_rowBottomPadding;
        }

        void setChipPadding(int padding) noexcept
        {
            m_chipPadding=padding;
        }

        int chipPadding() const noexcept
        {
            return m_chipPadding;
        }

        //! Plain state, not a qproperty (unlike chipPadding): it is message state, set from
        //! AbstractChatMessageContent::applyBubbleTransparency(), not a stylesheet knob. Records
        //! whether this row should reserve chipPadding() on all sides (see placedSize()) and
        //! paint its own small rounded background -- the caller is responsible for the actual
        //! "chip" style-property repolish (chatmessage.cpp keeps every Style::setStyleProperty()
        //! call for this section at the ChatMessageContent level, alongside "transparent"/
        //! "hovered", rather than reaching into style.hpp from this header).
        void setChipMode(bool enable) noexcept
        {
            m_chipMode=enable;
        }

        bool isChipMode() const noexcept
        {
            return m_chipMode;
        }

        //! Natural size of the row's own CONTENT: the internal layout's own sizeHint, bypassing
        //! this class' (concrete subclass') own sizeHint() override -- which in "row" mode
        //! reports the WHOLE bubble width to right-align the row within it -- and any QSS widget
        //! minimum, which would otherwise clamp a manually-placed "inline" row via setGeometry().
        //! This is the size an inline row is actually laid out at. The concrete
        //! ChatMessageBottom's ctor leading addStretch(1) contributes 0 to this -- the existing
        //! narrow-body widening rule already relies on the same fact for its own bottomW.
        //!
        //! Deliberately the LAYOUT's sizeHint, not QFrame::sizeHint(): the latter would also
        //! fold in this widget's own contentsMargins, which ROW mode sets for its top-pull /
        //! rowBottomPadding (see ChatMessageContent::updateBottomPlacement()) -- leaving those
        //! to contaminate the INLINE measurement, whose whole point is the row's bare content
        //! size. Layout::horizontal() zeroes the layout's own margins, so this is exactly the
        //! content size either way.
        QSize naturalSize() const
        {
            auto* l=layout();
            return (l!=nullptr) ? l->sizeHint() : QFrame::sizeHint();
        }

        //! The size this row is actually placed/reserved at -- naturalSize() grown by
        //! chipPadding() on every side while isChipMode(), unchanged otherwise. This, not
        //! naturalSize(), is what AbstractChatMessageContent::evaluateInlineBottom() records as
        //! bottomNaturalSize(): the chip's padding must be reserved space regardless of whether
        //! the row is CURRENTLY visible (see ChatMessageContent::updateBottomVisibility()) --
        //! reserving unconditionally on isChipMode() (a per-message state) keeps the bubble's size
        //! independent of visibility.
        QSize placedSize() const
        {
            auto sz=naturalSize();
            if (m_chipMode)
            {
                sz+=QSize{2*m_chipPadding,2*m_chipPadding};
            }
            return sz;
        }

    private:

        int m_rowMinWidth=DefaultRowMinWidth;
        int m_inlineBottomGap=DefaultInlineBottomGap;
        int m_inlineBottomYOffset=DefaultInlineBottomYOffset;
        int m_rowTopGap=DefaultRowTopGap;
        int m_rowBottomPadding=DefaultRowBottomPadding;
        int m_chipPadding=DefaultChipPadding;
        bool m_chipMode=false;
};

class UISE_DESKTOP_EXPORT AbstractChatMessageContent : public AbstractChatMessageChild
{
    Q_OBJECT

    public:

        using AbstractChatMessageChild::AbstractChatMessageChild;

        /**
         * @brief Set this bubble's up-to-7 content sections.
         * @param reply Defaulted, so every call site that predates the reply section keeps
         *  compiling unchanged.
         * @param comment Defaulted, so every call site that predates the comment section keeps
         *  compiling unchanged. Display order is senderHeader / header / reply / body / comment /
         *  reactions / bottom regardless of these parameters' position -- see
         *  ChatMessageContent::updateWidgets().
         * @param reactions Defaulted, so every call site that predates the reactions section
         *  keeps compiling unchanged.
         * @param senderHeader Defaulted, so every call site that predates the sender-header
         *  section (task-basic-group-chats-plan.md Stage 8) keeps compiling unchanged. Placed
         *  ABOVE header() -- see AbstractChatMessageSenderHeader's own doc comment for why it is
         *  a separate slot rather than folded into header().
         */
        void setWidgets(AbstractChatMessageBody* body, AbstractChatMessageHeader* header=nullptr,
                        AbstractChatMessageBottom* bottom=nullptr, AbstractChatMessageReply* reply=nullptr,
                        AbstractChatMessageComment* comment=nullptr,
                        AbstractChatMessageReactions* reactions=nullptr,
                        AbstractChatMessageSenderHeader* senderHeader=nullptr)
        {
            destroyWidget(m_senderHeader);
            m_senderHeader=senderHeader;
            destroyWidget(m_header);
            m_header=header;
            destroyWidget(m_body);
            m_body=body;
            destroyWidget(m_bottom);
            m_bottom=bottom;
            destroyWidget(m_reply);
            m_reply=reply;
            destroyWidget(m_comment);
            m_comment=comment;
            destroyWidget(m_reactions);
            m_reactions=reactions;
            rebuildSections();
            updateWidgets();
            wireSelectionExclusivity();
        }

        /**
         * @brief Attach, replace or remove the sender-header section after construction, without
         *  touching header()/body()/reply()/comment()/bottom().
         * @param senderHeader New section, or nullptr to remove it -- see clearSenderHeader().
         *  Destroys whatever sender-header section was previously set.
         *
         * For a sender identity resolved asynchronously after the bubble is already on screen
         * (ChatMessages::resolveSender()'s re-stamp, task-basic-group-chats-plan.md Stage 8) --
         * setWidgets() itself would also work, but would needlessly repeat header()/body()/
         * reply()/comment()/bottom(). Same shape as setReply()/setComment(); no
         * wireSelectionExclusivity() call, same reasoning as setReply() (no selectable text).
         */
        void setSenderHeader(AbstractChatMessageSenderHeader* senderHeader)
        {
            destroyWidget(m_senderHeader);
            m_senderHeader=senderHeader;
            rebuildSections();
            updateWidgets();
            // See setReply()'s identical re-application and setSelected()'s doc comment for why.
            if (m_senderHeader!=nullptr)
            {
                m_senderHeader->setSelected(isContentSelected());
                m_senderHeader->setSent(isContentSent());
            }
        }

        void clearSenderHeader()
        {
            setSenderHeader(nullptr);
        }

        /**
         * @brief Attach, replace or remove the reply section after construction, without
         *  touching header()/body()/comment()/bottom().
         * @param reply New section, or nullptr to remove it -- see clearReply(). Destroys
         *  whatever reply section was previously set.
         *
         * For a reply target resolved asynchronously (looked up after the bubble is already on
         * screen) or a reply whose original message is deleted while the bubble is visible --
         * setWidgets() itself would also work, but would needlessly repeat header()/body()/
         * comment()/bottom().
         */
        void setReply(AbstractChatMessageReply* reply)
        {
            destroyWidget(m_reply);
            m_reply=reply;
            rebuildSections();
            updateWidgets();
            // A section attached here (rather than via the initial setWidgets()) would
            // otherwise never learn the bubble's current selected/sent state -- see
            // setSelected()'s doc comment.
            if (m_reply!=nullptr)
            {
                m_reply->setSelected(isContentSelected());
                m_reply->setSent(isContentSent());
            }
        }

        void clearReply()
        {
            setReply(nullptr);
        }

        /**
         * @brief Attach, replace or remove the comment section after construction, without
         *  touching header()/body()/reply()/bottom().
         * @param comment New section, or nullptr to remove it -- see clearComment(). Destroys
         *  whatever comment section was previously set.
         *
         * For a forwarded message whose sender comments are edited/resolved after the bubble is
         * already on screen -- setWidgets() itself would also work, but would needlessly repeat
         * header()/body()/reply()/bottom().
         */
        void setComment(AbstractChatMessageComment* comment)
        {
            destroyWidget(m_comment);
            m_comment=comment;
            rebuildSections();
            updateWidgets();
            wireSelectionExclusivity();
            // See setReply()'s identical re-application and setSelected()'s doc comment for why.
            if (m_comment!=nullptr)
            {
                m_comment->setSelected(isContentSelected());
                m_comment->setSent(isContentSent());
            }
        }

        void clearComment()
        {
            setComment(nullptr);
        }

        /**
         * @brief Attach, replace or remove the reactions section after construction, without
         *  touching header()/body()/reply()/comment()/bottom().
         * @param reactions New section, or nullptr to remove it -- see clearReactions(). Destroys
         *  whatever reactions section was previously set.
         *
         * Unlike setReply()/setComment(), wireSelectionExclusivity() is deliberately NOT called
         * here -- a reactions section carries no selectable text, same reasoning as setReply().
         */
        void setReactions(AbstractChatMessageReactions* reactions)
        {
            destroyWidget(m_reactions);
            m_reactions=reactions;
            rebuildSections();
            updateWidgets();
            // See setReply()'s identical re-application and setSelected()'s doc comment for why.
            if (m_reactions!=nullptr)
            {
                m_reactions->setSelected(isContentSelected());
                m_reactions->setSent(isContentSent());
            }
        }

        void clearReactions()
        {
            setReactions(nullptr);
        }

        AbstractChatMessageSenderHeader* senderHeader() const noexcept
        {
            return m_senderHeader;
        }

        AbstractChatMessageHeader* header() const noexcept
        {
            return m_header;
        }

        AbstractChatMessageBody* body() const noexcept
        {
            return m_body;
        }

        AbstractChatMessageBottom* bottom() const noexcept
        {
            return m_bottom;
        }

        AbstractChatMessageReply* reply() const noexcept
        {
            return m_reply;
        }

        AbstractChatMessageComment* comment() const noexcept
        {
            return m_comment;
        }

        AbstractChatMessageReactions* reactions() const noexcept
        {
            return m_reactions;
        }

        int maximumBubbleWidth() const noexcept
        {
            return m_maximumBubbleWidth;
        }

        //! Returns body()->bubbleWidthHint(forMaxWidth), memoized against the CURRENT negotiation
        //! pass's forMaxWidth. updateBubbleWidth() below populates the memo before querying any
        //! section, so ChatMessageBottom::bubbleWidthHint() (the only other caller, needing the
        //! body's width to decide whether to widen the bubble) gets a plain lookup instead of a
        //! second real measurement -- for a body like ChatMessageImages that means one
        //! rebuildGrid() per negotiation pass instead of two. A stale forMaxWidth (call from
        //! outside a negotiation pass) falls back to a real, unmemoized call.
        int bodyWidthHint(int forMaxWidth)
        {
            if (m_body==nullptr)
            {
                return 0;
            }
            if (!m_bodyWidthHintValid || m_bodyWidthHintForMaxWidth!=forMaxWidth)
            {
                return m_body->bubbleWidthHint(forMaxWidth);
            }
            return m_bodyWidthHint;
        }

        //! Same memoization as bodyWidthHint() above, for comment() -- added so the section loop
        //! in updateBubbleWidth() no longer calls comment()->bubbleWidthHint() a SECOND time (a
        //! full document relayout for a ChatMessageText-backed comment) on top of the one
        //! evaluateInlineBottom() already needs.
        int commentWidthHint(int forMaxWidth)
        {
            if (m_comment==nullptr)
            {
                return 0;
            }
            if (!m_commentWidthHintValid || m_commentWidthHintForMaxWidth!=forMaxWidth)
            {
                return m_comment->bubbleWidthHint(forMaxWidth);
            }
            return m_commentWidthHint;
        }

        //! Same memoization as bodyWidthHint()/commentWidthHint() above, for reactions() --
        //! mandatory rather than optional: evaluateInlineBottom() reads
        //! trailingSection()->lastTextLineRect(), which per ChatMessageContentSection's own doc
        //! comment is meaningful only immediately after that section's bubbleWidthHint() ran for
        //! the CURRENT negotiation pass. Without this memo the section loop in updateBubbleWidth()
        //! would call reactions()->bubbleWidthHint() (a full flowPack() re-pack) a second time on
        //! top of the one evaluateInlineBottom() already needs, AND the inline decision would risk
        //! running against a stale packing if the two calls ever disagreed.
        int reactionsWidthHint(int forMaxWidth)
        {
            if (m_reactions==nullptr)
            {
                return 0;
            }
            if (!m_reactionsWidthHintValid || m_reactionsWidthHintForMaxWidth!=forMaxWidth)
            {
                return m_reactions->bubbleWidthHint(forMaxWidth);
            }
            return m_reactionsWidthHint;
        }

        //! The section the bottom row would be tucked into if there is room: the reactions slot
        //! when it holds at least one reaction, else the forward-comment slot when present,
        //! otherwise the body. (Display order is header/reply/body/comment/reactions/bottom --
        //! reactions sits closer to the bottom than comment, so a NON-EMPTY reactions section is
        //! the visually last content.)
        //!
        //! A non-null but EMPTY comment still wins over body -- see AbstractChatMessageComment's
        //! own doc comment, "it is what is visually last". Reactions is the deliberate EXCEPTION
        //! to that rule (see AbstractChatMessageReactions::isEmpty()'s own doc comment): unlike a
        //! comment (rare, and meaningful even empty -- a forwarded message's sender line), a
        //! reactions section is attached to essentially every message regardless of whether any
        //! reaction was ever set, so treating an empty one as trailing would force row-mode
        //! bottom placement almost universally. Gating on isEmpty() instead of visibility matches
        //! ChatMessageImages' own isHidden()-not-isVisible() reasoning: bubbles are measured
        //! off-screen, where isVisible() cannot be trusted.
        ChatMessageContentSection* trailingSection() const noexcept
        {
            if (m_reactions!=nullptr && !m_reactions->isEmpty())
            {
                return m_reactions;
            }
            if (m_comment!=nullptr)
            {
                return m_comment;
            }
            return m_body;
        }

        //! Whether the last evaluateInlineBottom() (run from updateBubbleWidth(), once per
        //! negotiation pass) decided the bottom row fits into the trailing space of the last
        //! text line, instead of needing a row of its own below the body/comment.
        bool isBottomInline() const noexcept
        {
            return m_bottomInline;
        }

        //! trailingSection()->lastTextLineRect() as it stood during the last evaluateInlineBottom()
        //! -- i.e. in trailingSection()'s own coordinates. Meaningful only when isBottomInline().
        QRect inlineLineRect() const noexcept
        {
            return m_inlineLineRect;
        }

        //! bottom()->placedSize() as it stood during the last evaluateInlineBottom() -- the size
        //! the row is actually laid out at, in BOTH modes (it is manually placed either way, see
        //! ChatMessageContent::positionBottom()). Despite the name, NOT bottom()->naturalSize():
        //! while the row is in chip mode this already includes its chip padding, which must be
        //! reserved space regardless of the row's current visibility -- see placedSize()'s
        //! own doc comment.
        QSize bottomNaturalSize() const noexcept
        {
            return m_bottomNaturalSize;
        }

        //! The bubble width evaluateInlineBottom() asked for to seat the row inline -- what
        //! ChatMessageBottom::bubbleWidthHint() returns while isBottomInline(). Meaningful only
        //! when isBottomInline().
        int inlineBubbleWidth() const noexcept
        {
            return m_inlineBubbleWidth;
        }

        //! Y the bottom row is placed at, in this content's own coordinates, as computed by the
        //! last negotiation pass -- see ChatMessageContent::positionBottom(), which applies it,
        //! and setMaximumBubbleWidth(), which computes it together with the extra height needed
        //! to accommodate it.
        int bottomY() const noexcept
        {
            return m_bottomY;
        }

        //! Ask this bubble to be at least `height` px tall overall, regardless of how little its
        //! own content needs. The host row (ChatMessage::updateAvatarForced()) uses this to keep
        //! a forced-visible avatar column's tail in sync with the bubble's own bottom edge: the
        //! avatar column (forcedAvatarSize + avatarBottomOffset tall) can be taller than a single
        //! one-line bubble, and ChatMessageAvatar paints the tail at the avatar column's OWN
        //! bottom edge -- so without this, a short bubble leaves the tail hanging below it.
        //!
        //! At the values chat.qss ships (28+6 = 34px, against a ~37px one-line bubble) this is a
        //! no-op for text bubbles, deliberately -- see the invariants on
        //! ChatMessageAvatar::forcedAvatarSize. It exists for hosts that retune the column
        //! upwards, or whose chat font makes bubbles shorter.
        //!
        //! The shortfall (if any) is reserved as blank space at the TOP of the bubble -- inside
        //! its own rounded/coloured box, ahead of header/reply/body/comment, via
        //! applyAvatarSyncPad() -- rather than by repositioning the whole bubble lower within a
        //! taller row. Padding the bubble itself keeps the vertical rhythm between this message
        //! and the PREVIOUS one in the same batch unchanged: the extra room reads as part of
        //! THIS bubble growing slightly, not as a bigger gap in front of it. 0 (the default)
        //! requests no minimum.
        //!
        //! Safe to call before this bubble has ever been negotiated (setContent() not called
        //! yet, or before the first updateBubbleWidth() pass) -- the request is simply recorded
        //! and takes effect starting with the next pass; renegotiateBubbleWidth() only re-runs
        //! one if a pass has already happened.
        void setMinimumBubbleHeight(int height)
        {
            if (m_minimumBubbleHeight==height)
            {
                return;
            }
            m_minimumBubbleHeight=height;
            renegotiateBubbleWidth();
        }

        int minimumBubbleHeight() const noexcept
        {
            return m_minimumBubbleHeight;
        }

        //! Extra blank space setMaximumBubbleWidth() last reserved at the TOP of the bubble to
        //! satisfy setMinimumBubbleHeight() -- see applyAvatarSyncPad()'s own doc comment. 0
        //! when minimumBubbleHeight() is already met by the bubble's own natural content.
        int avatarSyncPad() const noexcept
        {
            return m_avatarSyncPad;
        }

        /**
         * @brief Set whether this bubble is currently selected (selection-mode checkbox).
         * @param enable New state.
         *
         * An override MUST also call rememberSelected(enable) (typically first) so that
         * setReply()/setComment() can re-apply the current state to a section attached AFTER
         * this was last called -- otherwise a section attached asynchronously (a reply target
         * resolved late, or forwarded comments arriving after the bubble is already on screen)
         * silently never receives the state at all, since AbstractChatMessage calls this once
         * per state change, not once per section.
         */
        virtual void setSelected(bool enable) =0;

        //! See setSelected() -- same "must call rememberSent()" contract, for the [sent="..."]
        //! QSS state instead of [selected="..."].
        virtual void setSent(bool enable) =0;

        //! Bubble tail/corner-radius geometry side -- independent of setSent()'s colour, so a
        //! sent message aligned to the left still gets a left-pointing tail (see chat.qss
        //! [right=...] rules). Default no-op: unlike setSent()/setSelected(), no section other
        //! than the bubble itself keys QSS on this, so there is nothing to fan out.
        virtual void setRight(bool /*enable*/) {}

        //! Whether this bubble is CURRENTLY painted with no background/min-width, i.e. bare
        //! content over the chat wallpaper -- see updateBubbleTransparency()'s own doc comment
        //! for how this is decided. False for every content type whose body never reports
        //! isBubbleTransparentHint(), so this is a pure opt-in with no effect on existing bodies.
        bool isBubbleTransparent() const noexcept
        {
            return m_bubbleTransparent;
        }

        //! Marks the time/status row as state the user must not miss, e.g. a message that is
        //! still being sent or failed to send. Since the chip of a transparent bubble is now always
        //! visible, this no longer changes visibility (kept for API compatibility and for
        //! concrete contents that may want to react via applyBottomPinned()). Geometry is
        //! untouched: the chip's padding is reserved from bottom()->isChipMode() alone, never from
        //! whether the row is currently shown. A no-op when the value does not change.
        void setBottomPinned(bool enable)
        {
            if (m_bottomPinned==enable)
            {
                return;
            }
            m_bottomPinned=enable;
            applyBottomPinned(enable);
        }

        bool isBottomPinned() const noexcept
        {
            return m_bottomPinned;
        }

        void updateBubbleWidth(int forMaxWidthIn);

        //! Re-runs updateBubbleWidth() against the SAME forMaxWidthIn it was last called with --
        //! for a section whose own natural size changed without any resize/scroll (e.g. an
        //! image tile's dimensions or available-resolution ceiling resolving asynchronously
        //! after the section was first laid out from placeholder/conservative values). A no-op
        //! before the first real updateBubbleWidth() call (ChatMessagesView::adjustMessagesSizes()
        //! always runs at least one before any section could have real content to react to).
        //! Unlike the normal top-down flow (ChatMessagesView drives every updateBubbleWidth()
        //! call), this lets a BODY request its own re-layout -- see ChatMessageImages::
        //! updateItem() for the motivating case.
        //! @return Whether a pass actually ran (false before the first real one).
        bool renegotiateBubbleWidth();

        const auto& sections() const
        {
            return m_sections;
        }

        QSize sizeHint() const override;

        //! Re-apply the inline bottom's manual geometry against this content's CURRENT
        //! contentsRect() -- a no-op default, and a no-op in the override too when
        //! !isBottomInline(). Idempotent and cheap enough to call from resizeEvent() as well as
        //! from setMaximumBubbleWidth()'s tail: resize(sizeHint()) there is itself a no-op when
        //! the size didn't change, which would otherwise leave a stale inline position on screen.
        //! Public (unlike updateBottomPlacement() below): ChatMessageBottom itself calls this,
        //! via chatContent(), after a status/edited/seen change that could shift its own natural
        //! size -- see e.g. ChatMessageBottom::setEdited().
        virtual void positionBottom() {}

        //! Refreshes every section's cached layout item (clearing the stale QWidgetItemV2
        //! per-child size-hint cache Qt keeps once a widget has been shown -- see
        //! ChatMessageContentWrapper::showEvent()'s own doc comment for the mechanism) and then
        //! re-applies the inline bottom's position. Walks sections() rather than layout()'s own
        //! items, unlike the loop this replaces, specifically so an inline bottom -- which is no
        //! longer IN the layout -- is still covered. Public: ChatMessageContentWrapper (an
        //! unrelated class that only holds a content() pointer) calls this from its own
        //! showEvent().
        void relayoutSections()
        {
            // refreshSectionHints() only drops the cached hints and invalidates m_layout; the
            // activate() below is still needed on top of it -- invalidate() alone does not
            // reposition anything, so positionBottom() further down would otherwise read
            // trailingSection()'s geometry from BEFORE this call -- exactly the "child's own
            // internal layout only gets activated on first show" trap this whole method exists to
            // correct for (see the comment this replaced, still accurate for why the per-section
            // updateGeometry() calls are needed at all).
            refreshSectionHints();
            if (layout()!=nullptr)
            {
                layout()->activate();
            }

            // Re-NEGOTIATE, not merely re-apply: the hints just refreshed above are the very
            // inputs bottomY()/the reserved bottom height were derived from, and a first show is
            // exactly when they change (a section measured while still hidden reports a stale
            // one). Re-applying the cached placement here instead is what made the bottom row
            // visibly jump a frame later, once some unrelated pass happened to recompute it.
            // Falls back to a plain re-place before the first real negotiation has run.
            if (!renegotiateBubbleWidth())
            {
                positionBottom();
            }
        }

    signals:

        void bubbleWidthUpdated();

        //! Emitted whenever updateBubbleTransparency() actually changes isBubbleTransparent() --
        //! never on a call that leaves it unchanged. ChatMessage connects this to
        //! ChatMessageAvatar::setBubbleTransparent(), since the tail is painted by a sibling
        //! widget this class knows nothing about.
        void bubbleTransparencyUpdated(bool enable);

    protected:

        virtual void updateWidgets() =0;

        //! Recomputes isBubbleTransparent() from body()->isBubbleTransparentHint() combined with
        //! message-level state the body itself knows nothing about -- see the .cpp definition for
        //! the exact combination (edited/forwarded/replied-to/reacted-to/selected all force the
        //! ordinary opaque bubble regardless of the body's own hint).
        //!
        //! Called from exactly two places: the top of updateBubbleWidth() -- every negotiation
        //! pass already means body/header/reply/reactions/editedDatetime are all current, and
        //! ChatMessageBottom::bubbleWidthHint() (queried later in the SAME pass) must already see
        //! the result -- and from setSelected(), the one state change that does not itself trigger
        //! a negotiation pass. A no-op when the value does not actually change: applyBubbleTransparency()
        //! and bubbleTransparencyUpdated() only fire on a genuine flip.
        void updateBubbleTransparency();

        //! Apply a CHANGE in isBubbleTransparent() to this concrete content's own widgets --
        //! typically Style::setStyleProperty(this,"transparent",enable), bottom()->setChipMode(),
        //! and re-asserting the bottom row's visibility. A no-op default: a concrete content
        //! type with no bubble-background QSS to drop has nothing to do here.
        virtual void applyBubbleTransparency(bool /*enable*/) {}

        //! Flip bottom() in/out of the concrete content's own layout when isBottomInline() has
        //! actually CHANGED since the last call -- a no-op default for a content type that never
        //! goes inline. Called from setMaximumBubbleWidth() AFTER every section's
        //! updateMaximumBubbleWidth() (so the trailing section's final geometry/height is known)
        //! and BEFORE updateGeometry()/resize(). Must not repolish (Style::updateWidgetStyle())
        //! or reparent (setParent()) anything -- both are expensive and this can run once per
        //! message on every chat load; see [[todo-chat-message-paint-and-layout-cost]].
        virtual void updateBottomPlacement() {}

        //! Reserve exactly `pad` px of blank space at the TOP of the concrete layout, ahead of
        //! header/reply/body/comment -- see setMinimumBubbleHeight()'s own doc comment for why.
        //! A no-op default for a content type with no such layout to touch. Called from
        //! setMaximumBubbleWidth(), which keeps avatarSyncPad() in sync with
        //! minimumBubbleHeight() every negotiation pass -- growing/shrinking the reserved space
        //! shifts every section below it, and the manually-placed bottom() row with them (both
        //! read the SAME layout's own sizeHint(), via sectionsBottom/lineBottom), so the whole
        //! visible stack moves down/up together while the bubble's own bottom edge (and hence
        //! the tail beside it) stays exactly where minimumBubbleHeight() puts it. Must not
        //! repolish or reparent anything -- same constraint as updateBottomPlacement() above,
        //! for the same reason (can run once per message on every chat load). An override that
        //! DOES reserve real layout space must also invalidate that layout before returning --
        //! the caller reads this content's own sizeHint() (which reflects it) immediately after.
        virtual void applyAvatarSyncPad(int /*pad*/) {}

        //! Apply a CHANGE in isBottomPinned() -- typically just re-deriving the bottom row's
        //! visibility. A no-op default. Declared after every other virtual of this class on
        //! purpose (a new virtual goes last).
        virtual void applyBottomPinned(bool /*enable*/) {}

        //! Record the current selected/sent state -- see setSelected()'s doc comment for why an
        //! override must call these. isContentSelected()/isContentSent() below read it back.
        void rememberSelected(bool enable) noexcept
        {
            m_selected=enable;
        }

        void rememberSent(bool enable) noexcept
        {
            m_sent=enable;
        }

        bool isContentSelected() const noexcept
        {
            return m_selected;
        }

        bool isContentSent() const noexcept
        {
            return m_sent;
        }

        //! Safety net for a section changing HEIGHT without anybody re-measuring the bubble.
        //!
        //! This bubble is not sized by a layout: only setMaximumBubbleWidth() ever resizes it (to
        //! sizeHint()). A section that grows or shrinks on its own (a file row swapped for a voice
        //! row, an info line toggled, a caption re-wrapped, ...) only invalidates this bubble's
        //! INNER layout, which then re-activates inside the unchanged bubble rect -- so the bottom
        //! of the content, or the manually placed bottom row, ends up clipped, and nothing repairs
        //! it later. On a LayoutRequest that finds height() != sizeHint().height() on a visible,
        //! already negotiated bubble, this re-runs the negotiation. A no-op (one comparison) in
        //! every healthy case, including the LayoutRequest that setMaximumBubbleWidth() itself
        //! posts. Hidden bubbles are left to ChatMessageContentWrapper::showEvent()/
        //! ChatMessage::showEvent(), which already repair those.
        bool event(QEvent* event) override;

    private:

        //! Rebuilds m_sections from whichever of m_header/m_reply/m_body/m_comment/m_bottom are
        //! currently non-null, in DISPLAY order, wiring each via setChatMessage()/
        //! setChatContent(). Called by setWidgets(), setReply() and setComment() -- previously
        //! setWidgets() only ever ran once per instance and just push_back()'d into
        //! m_sections without clearing it first, which left stale (dangling, past their
        //! destroyWidget() calls) entries the moment it ran a second time; setReply() makes a
        //! second run reachable, so this clears first.
        void rebuildSections();

        //! Body and comment are two independent text widgets (see AbstractChatMessageComment's
        //! own class doc comment on why comment is a sibling of body, not a subclass) -- without
        //! this, both could hold a live selection at once and a quote would silently come out as
        //! "body text\ncomment text" (see ChatMessage::selectedText()'s join). Connects each
        //! section's selectionChanged so that acquiring a NEW selection in one clears the other,
        //! matching how ChatMessagesView::clearOtherContentsSelection() already treats selection
        //! as one-at-a-time across whole messages. Re-run (and so re-wired against the current
        //! m_body/m_comment) by setWidgets() and setComment() -- setReply() never touches either,
        //! so it has no need to call this.
        void wireSelectionExclusivity()
        {
            if (m_body==nullptr || m_comment==nullptr)
            {
                return;
            }
            // setComment() can re-run this later against an UNCHANGED body (only the comment
            // section itself was replaced/reattached) -- guard against piling up a fresh pair of
            // connections on that same body every time, which would fire the (harmlessly
            // idempotent, but pointless) clear callback multiple times per selection change.
            if (m_body==m_wiredSelectionBody && m_comment==m_wiredSelectionComment)
            {
                return;
            }
            m_wiredSelectionBody=m_body;
            m_wiredSelectionComment=m_comment;
            connect(m_body,&AbstractChatMessageBody::selectionChanged,this,
                [this]()
                {
                    if (m_clearingSelection || m_body==nullptr || m_comment==nullptr)
                    {
                        return;
                    }
                    if (!m_body->selectedText().isEmpty())
                    {
                        m_clearingSelection=true;
                        m_comment->clearContentSelection();
                        m_clearingSelection=false;
                    }
                }
            );
            connect(m_comment,&AbstractChatMessageComment::selectionChanged,this,
                [this]()
                {
                    if (m_clearingSelection || m_body==nullptr || m_comment==nullptr)
                    {
                        return;
                    }
                    if (!m_comment->selectedText().isEmpty())
                    {
                        m_clearingSelection=true;
                        m_body->clearContentSelection();
                        m_clearingSelection=false;
                    }
                }
            );
        }

        QPointer<AbstractChatMessageSenderHeader> m_senderHeader=nullptr;
        QPointer<AbstractChatMessageHeader> m_header=nullptr;
        QPointer<AbstractChatMessageReply> m_reply=nullptr;
        QPointer<AbstractChatMessageBody> m_body=nullptr;
        QPointer<AbstractChatMessageComment> m_comment=nullptr;
        QPointer<AbstractChatMessageReactions> m_reactions=nullptr;
        QPointer<AbstractChatMessageBottom> m_bottom=nullptr;

        //! The (body, comment) pair wireSelectionExclusivity() last connected -- see its own doc
        //! comment.
        QPointer<AbstractChatMessageBody> m_wiredSelectionBody=nullptr;
        QPointer<AbstractChatMessageComment> m_wiredSelectionComment=nullptr;

        bool m_selected=false;
        bool m_sent=false;
        bool m_clearingSelection=false;
        bool m_bubbleTransparent=false;
        bool m_bottomPinned=false;

        std::vector<ChatMessageContentSection*> m_sections;
        int m_maximumBubbleWidth=0;
        int m_lastForMaxWidth=0;
        bool m_everNegotiated=false;

        //! True while updateBubbleWidth() runs -- event() must not start a nested negotiation.
        bool m_inNegotiation=false;
        //! Consecutive automatic re-negotiations event() started without the bubble's height
        //! catching up with its sizeHint() -- bounds the retries (min/max constraints could keep
        //! the two apart for good, and every pass posts another LayoutRequest). Reset the moment
        //! they agree again.
        int m_autoRemeasureCount=0;

        int m_bodyWidthHint=0;
        int m_bodyWidthHintForMaxWidth=0;
        bool m_bodyWidthHintValid=false;

        int m_commentWidthHint=0;
        int m_commentWidthHintForMaxWidth=0;
        bool m_commentWidthHintValid=false;

        int m_reactionsWidthHint=0;
        int m_reactionsWidthHintForMaxWidth=0;
        bool m_reactionsWidthHintValid=false;

        //! Decides whether the bottom row fits inline (into the trailing space of
        //! trailingSection()'s last text line) or needs its own row below, and if inline,
        //! records exactly where -- see the algorithm's own doc comment (chatmessage.cpp).
        //! Called once per updateBubbleWidth() pass, after body/comment are measured (so
        //! trailingSection()->lastTextLineRect() reflects the current pass) and before the
        //! section-hint loop (so bottom()'s own bubbleWidthHint() can read the result via
        //! isBottomInline()/inlineBubbleWidth()).
        void evaluateInlineBottom(int forMaxWidth);

        //! Drops every section's own cached QWidgetItemV2 size-hint (the mechanism
        //! relayoutSections()'s own doc comment describes) and invalidates m_layout so its
        //! aggregate sizeHint() re-derives from the now-fresh per-child hints on next read.
        //! Hints only -- does NOT activate() the layout or move/resize anything, so it is safe to
        //! call from setMaximumBubbleWidth() before bottom()'s own geometry has been decided.
        //! Shared by relayoutSections() (which activates and repositions afterwards) and
        //! setMaximumBubbleWidth() (which reads sectionsBottom off the freshly-aggregated hint
        //! before doing either).
        void refreshSectionHints()
        {
            for (auto* section : m_sections)
            {
                if (section!=nullptr)
                {
                    section->updateGeometry();
                }
            }
            if (layout()!=nullptr)
            {
                layout()->invalidate();
            }
        }

        bool m_bottomInline=false;
        QRect m_inlineLineRect;
        QSize m_bottomNaturalSize;
        int m_inlineBubbleWidth=0;
        //! Extra bubble height sizeHint() must report on top of the layout's own -- bottom() is
        //! never a layout item (it is manually placed in BOTH modes), so this is what actually
        //! reserves room for it: 0 whenever it fits entirely within the trailing section's own
        //! dead space below its last line, otherwise just the shortfall. Computed once, in
        //! setMaximumBubbleWidth(), after the trailing section's FINAL (post-pin-rewrap) height
        //! is known.
        int m_bottomExtraHeight=0;
        //! See bottomY().
        int m_bottomY=0;

        //! See setMinimumBubbleHeight().
        int m_minimumBubbleHeight=0;
        //! See avatarSyncPad(). Tracked here (not just as the concrete spacer's own size) so
        //! setMaximumBubbleWidth() can recover this bubble's true NATURAL height (i.e. with the
        //! pad's own contribution subtracted back out) from AbstractChatMessageChild::sizeHint(),
        //! which already includes whatever pad is currently applied.
        int m_avatarSyncPad=0;

        void setMaximumBubbleWidth(int width);
};

class UISE_DESKTOP_EXPORT AbstractChatMessage : public WidgetQFrame
{
    Q_OBJECT

    Q_PROPERTY(bool selectorPositionLeft READ isSelectorOnLeft WRITE setSelectorOnLeft NOTIFY selectorPositionChanged FINAL)

    //! Transient jump-to-message highlight -- see startHighlight()/highlightRect() below.
    //! highlightColor's own alpha combines multiplicatively with highlightOpacity, same
    //! convention as RippleOverlay::rippleColor/rippleOpacity (see ripple.hpp): a fully opaque
    //! QSS colour plus a fractional opacity is the usual way to tune this.
    Q_PROPERTY(QColor highlightColor READ highlightColor WRITE setHighlightColor)
    Q_PROPERTY(qreal highlightOpacity READ highlightOpacity WRITE setHighlightOpacity)
    Q_PROPERTY(int highlightHoldMs READ highlightHoldMs WRITE setHighlightHoldMs)
    Q_PROPERTY(int highlightFadeMs READ highlightFadeMs WRITE setHighlightFadeMs)
    //! QEasingCurve::Type as int (e.g. 6=OutCubic) -- same qproperty-*EasingCurveType idiom as
    //! RippleOverlay::rippleEasingCurveType (ripple.hpp).
    Q_PROPERTY(int highlightEasingCurveType READ highlightEasingCurveType WRITE setHighlightEasingCurveType)

    public:

        enum class Direction
        {
            Sent,
            Received
        };

        enum class AlignSent
        {
            Right,
            Left
        };

        using WidgetQFrame::WidgetQFrame;

        void setDirection(Direction direction, AlignSent alignSent=AlignSent::Left)
        {
            m_direction=direction;
            m_alignSent=alignSent;
            updateRight();
        }

        //! Change only the alignment of sent messages, e.g. in response to a live app setting or
        //! an AbstractChatMessagesView Auto-mode flip -- direction() (sent/received) is untouched.
        //! No-op if unchanged. Always re-runs updateAlignment() (not just when isRight() itself
        //! flips): a Received message's isRight() never changes regardless of alignSent (see
        //! updateRight()), but ChatMessage::updateAlignment() also reads alignSent() directly
        //! (forcing the avatar visible once sent and received messages share the same side), so
        //! it must still be recomputed for a Received message.
        void setAlignSent(AlignSent alignSent)
        {
            if (m_alignSent==alignSent)
            {
                return;
            }
            m_alignSent=alignSent;
            updateRight();
            updateAlignment();
        }

        //! Group-chat mode: an INCOMING message's avatar is forced visible on the last message of
        //! its batch regardless of alignSent() -- a group chat must identify who sent each batch
        //! even while "Position of my messages" puts sent and received on opposite sides, the
        //! usual default. Pushed uniformly onto every message in a view by
        //! AbstractChatMessagesView::setSenderAvatarsAlways() (ChatMessagesView::makeMessage() /
        //! applySenderAvatarsAlwaysToMessages()), never set per-row by app code, exactly as
        //! setAlignSent() itself is. False (personal chats) reproduces the historical
        //! alignSent()-only policy bit for bit -- see ChatMessage::updateAvatarForced()'s own doc
        //! comment for the geometry-vs-visibility split this flag drives. A plain member, never a
        //! Q_PROPERTY: changeEvent() re-derives the forced avatar geometry after every QSS
        //! repolish, and a QSS-backed value would be silently reset back to false by that repolish
        //! (see setAlignSent()'s sibling concern, though this one is not itself QSS-driven -- it
        //! would only become a problem if a future change made it one; kept a plain member so
        //! that can never happen by accident).
        //! No-op if unchanged. Always re-runs updateAlignment(): direction()/alignSent() are
        //! untouched, but the forced avatar geometry (column width, avatar size) depends on this
        //! flag too and must be recomputed even for a message whose isRight()/avatarShown() does
        //! not itself flip.
        void setSenderAvatarsAlways(bool enable)
        {
            if (m_senderAvatarsAlways==enable)
            {
                return;
            }
            m_senderAvatarsAlways=enable;
            updateAlignment();
        }

        bool senderAvatarsAlways() const noexcept
        {
            return m_senderAvatarsAlways;
        }

        //! Re-derive whether this row's sender-name section (AbstractChatMessageSenderHeader, when
        //! one is attached) should be showing: it belongs on the FIRST message of a sender's batch
        //! only, so that a run of messages from one person is labelled once rather than on every
        //! bubble. No-op when no such section is attached, i.e. in every personal chat.
        //!
        //! Called automatically whenever this row's own batch position changes
        //! (ChatMessage::updateFirstInBatch()) and whenever its content is (re)attached
        //! (updateContent()). A HOST must call it once more after it sets or clears the section's
        //! title, since an empty title is rendered as "no section at all" and the host's own title
        //! typically arrives asynchronously, long after the section was attached -- see
        //! AbstractChatMessageSenderHeader::setSenderTitle()'s own doc comment.
        virtual void updateSenderHeaderVisible() {}

        AbstractChatSeparator* topSeparator() const noexcept
        {
            return m_topSeparator;
        }

        void setTopSeparator(AbstractChatSeparator* sep)
        {
            destroyWidget(m_topSeparator);
            m_topSeparator=sep;
            updateTopSeparator();
            emit topSeparatorUpdated();
        }

        bool isSelectionMode() const noexcept
        {
            return m_selectionMode;
        }

        bool isSelected() const noexcept
        {
            return m_selected;
        }

        AlignSent alignSent() const noexcept
        {
            return m_alignSent;
        }

        virtual void setAvatarPath(WithPath /*path*/) {}
        virtual WithPath avatarPath() const { return WithPath{};}

        virtual void setAvatarSource(std::shared_ptr<AvatarSource> /*avatarSource*/) {}
        virtual std::shared_ptr<AvatarSource> avatarSource() const {return std::shared_ptr<AvatarSource>{};}

        //! Sender name behind the avatar's initials fallback, drawn when the path resolves to no
        //! uploaded photo -- without it every avatar renders the generic "no name" placeholder
        //! instead (see AvatarWidget::setAvatarName()). Set it alongside setAvatarPath().
        virtual void setAvatarName(std::string /*name*/) {}

        //! The sender-avatar IMAGE widget itself (not the column it sits in). Used by
        //! ChatFloatingAvatar to copy path/source/name/size onto its own floating copy, and by
        //! ChatMessagesView::updateFloatingAvatar() to test this batch's anchored avatar's own
        //! on-screen rect -- only while it is still in its NATURAL (non-obscured) state, since
        //! setAvatarObscured(true) hides it and its geometry is not meaningful to query
        //! afterwards (see that method's own doc comment). isAvatarVisible() alone is not enough
        //! for that on-screen test -- it is setVisible(false) on every row except the batch's
        //! last, so isVisibleTo() against the viewport is what actually distinguishes "this row's
        //! avatar is on screen" from "row loaded but its avatar suppressed" (by either cause).
        //! Its size() stays correct even while hidden (a fixed size resizes eagerly), but its
        //! POSITION does not participate in row layout while hidden -- use avatarColumnWidget()
        //! for horizontal placement, never this. Null on a message type that renders no avatar.
        virtual AvatarWidget* avatarWidget() const {return nullptr;}

        //! The avatar COLUMN widget -- the fixed-width strip reserved beside the bubble, laid out
        //! on EVERY row of a batch regardless of whether that row's own avatar image is shown
        //! (its width tracks only the current avatar-visibility mode, not isLastInBatch()). The
        //! only reliable source of the avatar's horizontal position on a row whose own avatar
        //! image is suppressed. Null on a message type that renders no avatar.
        virtual QWidget* avatarColumnWidget() const {return nullptr;}

        //! Hide this row's own anchored avatar image (true), or show it again (false), INSTANTLY
        //! in both directions -- no animation either way. Used by
        //! ChatMessagesView::updateFloatingAvatar() so that at most one avatar is ever rendered
        //! at a given screen position: rather than fading ChatFloatingAvatar in/out as it nears
        //! this row's own anchored one (which flickered right at the handoff), the anchored one
        //! is switched off while the floating copy is over it and back on once it has moved off,
        //! with the floating copy itself just tracking smoothly throughout. The two sit in
        //! exactly the same place, so animating either side of the swap would be visible as a
        //! blink -- hence no animation.
        //!
        //! Implementations must leave the widget in its layout (ChatMessage does this with
        //! opacity, not setVisible()): updateFloatingAvatar() keeps reading the avatar's rect
        //! while it is obscured, both to park the floating copy and to test whether it is still
        //! covering it. No-op on a message type that renders no avatar.
        virtual void setAvatarObscured(bool /*obscured*/) {}

        bool isAvatarVisible() const noexcept
        {
            return m_avatarVisible;
        }

        Direction direction() const noexcept
        {
            return m_direction;
        }

        bool isIncoming() const noexcept
        {
            return m_direction==Direction::Received;
        }

        bool isContentVisible() const noexcept
        {
            return m_contentVisible;
        }

        void setContent(AbstractChatMessageContent* content)
        {
            destroyWidget(m_content);
            m_content=content;

            // The new content has not been told the batch position yet -- let the next
            // setFirstInBatch()/setLastInBatch() through even if the value is unchanged.
            m_firstInBatchApplied=false;
            m_lastInBatchApplied=false;

            m_content->setChatMessage(this);
            updateContent();
            emit contentUpdated();
        }

        AbstractChatMessageContent* content() const noexcept
        {
            return m_content;
        }

        /**
         * @brief Widget the content bubble is ultimately parented to.
         *
         * Callers that build the content (and everything they nest inside it) should use this as
         * the parent rather than the message itself: the content ends up under this widget either
         * way, and building it elsewhere first means the whole subtree is reparented later, which
         * with an app-wide stylesheet runs QWidgetPrivate::inheritStyle() over every descendant
         * and re-polishes it against the QSS.
         *
         * Defaults to the message widget itself; subclasses that wrap the content in an
         * intermediate frame override this to return that frame.
         */
        virtual QWidget* contentParentWidget()
        {
            return this;
        }

        QDateTime datetime() const
        {
            return m_dateTime;
        }

        //! When this message was last edited, or an invalid QDateTime if it never was -- which is
        //! how "not edited" is expressed, there is no separate flag. Drives both the bottom row's
        //! "edited" marker and the created/edited tooltip shared by that marker and the time
        //! label, see ChatMessage::updateDateTime().
        QDateTime editedDatetime() const
        {
            return m_editedDateTime;
        }

        void setSelectDetectionBlocked(bool enable)
        {
            m_blockSelectDetection=enable;
        }

        bool isSelectDetectionBlocked() const noexcept
        {
            return m_blockSelectDetection;
        }

        void detectMouseSelection(std::optional<bool> select={});

        void setSelectorOnLeft(bool value)
        {
            m_selectorPositionLeft=value;
            emit selectorPositionChanged(value);
        }

        bool isSelectorOnLeft() const noexcept
        {
            return m_selectorPositionLeft;
        }

        virtual int bubbleOuterWidth() const =0;

        virtual QString selectedText() const {return QString{};}

        //! selectedText() restricted to a selection the user actually made. ChatMessageCall,
        //! AbstractChatMessageError and AbstractChatMessageInvitation all return a synthesized
        //! summary from selectedText() with nothing selected (a deliberate fallback for the
        //! per-message Copy menu item), so a whole-list scan for "who has a selection" MUST use
        //! this instead -- see the hasSelectableText() contract at AbstractChatMessageBody.
        QString genuinelySelectedText() const
        {
            auto* c=content();
            auto* body=c!=nullptr ? c->body() : nullptr;
            auto* comment=c!=nullptr ? c->comment() : nullptr;
            const bool selectable=(body!=nullptr && body->hasSelectableText())
                || (comment!=nullptr && comment->hasSelectableText());
            if (!selectable)
            {
                return QString{};
            }
            return selectedText();
        }

        //! genuinelySelectedText() in every clipboard flavour.
        ChatClipboardText genuinelySelectedClipboardText() const
        {
            auto* c=content();
            auto* body=c!=nullptr ? c->body() : nullptr;
            auto* comment=c!=nullptr ? c->comment() : nullptr;
            std::vector<ChatClipboardText> parts;
            if (body!=nullptr && body->hasSelectableText())
            {
                parts.push_back(body->selectedClipboardText());
            }
            if (comment!=nullptr && comment->hasSelectableText())
            {
                parts.push_back(comment->selectedClipboardText());
            }
            return joinChatClipboardText(parts);
        }

        //! Start of the selection genuinelySelectedText() reports, in the owning section's own
        //! text positions (see AbstractChatMessageBody::selectionStart()), or -1 if none. Same
        //! body-then-comment order as ChatMessage::selectedText(): when both hold a selection
        //! the text is their concatenation, and the offset is the body's own.
        int genuineSelectionStart() const
        {
            if (genuinelySelectedText().isEmpty())
            {
                return -1;
            }
            auto* c=content();
            auto* body=c!=nullptr ? c->body() : nullptr;
            auto* comment=c!=nullptr ? c->comment() : nullptr;
            if (body!=nullptr && body->hasSelectableText() && !body->selectedText().isEmpty())
            {
                return body->selectionStart();
            }
            if (comment!=nullptr)
            {
                return comment->selectionStart();
            }
            return -1;
        }

        //! Where `quote` sits inside this message, in THIS widget's own coordinates (see
        //! AbstractChatMessageBody::textRect()); body first, then comment -- the same order
        //! startHighlight() uses to tint it. Null QRect if it isn't found.
        QRect quoteRect(const QString& quote, int quoteOffset=-1) const
        {
            auto* c=content();
            if (c==nullptr || quote.isEmpty())
            {
                return QRect{};
            }
            if (auto* body=c->body())
            {
                auto r=body->textRect(quote,quoteOffset);
                if (!r.isNull())
                {
                    return QRect(body->mapTo(this,r.topLeft()),r.size());
                }
            }
            if (auto* comment=c->comment())
            {
                auto r=comment->textRect(quote,quoteOffset);
                if (!r.isNull())
                {
                    return QRect(comment->mapTo(this,r.topLeft()),r.size());
                }
            }
            return QRect{};
        }

        bool isFirstInBatch() const
        {
            return m_firstInBatch;
        }

        bool isLastInBatch() const
        {
            return m_lastInBatch;
        }

        bool isRight() const
        {
            return m_right;
        }

        QColor highlightColor() const noexcept
        {
            return m_highlightColor;
        }

        void setHighlightColor(const QColor& color) noexcept
        {
            m_highlightColor=color;
        }

        qreal highlightOpacity() const noexcept
        {
            return m_highlightOpacity;
        }

        void setHighlightOpacity(qreal value) noexcept
        {
            m_highlightOpacity=value;
        }

        int highlightHoldMs() const noexcept
        {
            return m_highlightHoldMs;
        }

        void setHighlightHoldMs(int value) noexcept
        {
            m_highlightHoldMs=value;
        }

        int highlightFadeMs() const noexcept
        {
            return m_highlightFadeMs;
        }

        void setHighlightFadeMs(int value) noexcept
        {
            m_highlightFadeMs=value;
        }

        int highlightEasingCurveType() const noexcept
        {
            return m_highlightEasingCurveType;
        }

        void setHighlightEasingCurveType(int value) noexcept
        {
            m_highlightEasingCurveType=value;
        }

        //! True for as long as any part of the highlight (hold or fade) is still visible.
        bool isHighlighted() const noexcept
        {
            return m_highlightFactor>0.0;
        }

    public slots:

        void toggleSelected()
        {
            setSelected(!isSelected());
        }

        void clearContentSelection()
        {
            if (m_content)
            {
                m_content->clearContentSelection();
            }
        }

        void setSelectionMode(bool enable)
        {
            if (m_selectionMode==enable)
            {
                return;
            }

            if (!enable)
            {
                setSelected(false);
                setSelectDetectionBlocked(false);
            }
            m_selectionMode=enable;
            updateSelectionMode();
            emit selectionModeUpdated();
        }

        void setSelected(bool enable)
        {
            if (m_selected==enable)
            {
                return;
            }
            clearContentSelection();
            m_selected=enable;
            updateSelection();
            emit selectionUpdated(m_selected);
        }

        //! No-op when the value is unchanged AND already applied once: ChatMessagesView::
        //! adjustMessageList() re-sets this on every loaded row on every pass, and each real
        //! update costs a style-property write plus updateGeometry() (see
        //! ChatMessage::updateLastInBatch()). The "applied" latch keeps the very first call
        //! effective even when it equals the member's default, and setContent() clears it, since
        //! a freshly attached content has not seen the current value yet.
        void setLastInBatch(bool enable)
        {
            if (m_lastInBatchApplied && m_lastInBatch==enable)
            {
                return;
            }
            m_lastInBatchApplied=true;
            m_lastInBatch=enable;
            updateLastInBatch();
            emit lastInBatchUpdated();
        }

        //! See setLastInBatch().
        void setFirstInBatch(bool enable)
        {
            if (m_firstInBatchApplied && m_firstInBatch==enable)
            {
                return;
            }
            m_firstInBatchApplied=true;
            m_firstInBatch=enable;
            updateFirstInBatch();
            emit firstInBatchUpdated();
        }

        void setContentVisible(bool enable)
        {
            m_contentVisible=enable;
            updateContentVisible();
            emit contentVisibilityUpdated();
        }

        void setAvatarVisible(bool enable)
        {
            m_avatarVisible=enable;
            updateAvatarVisible();
            emit avatarVisibilityUpdated();
        }

        void setDateTime(const QDateTime& dt)
        {
            m_dateTime=dt;
            updateDateTime();
            emit dateTimeUpdated();
        }

        //! Pass an invalid QDateTime (the default) for a message that has never been edited --
        //! see editedDatetime(). Routed through the same updateDateTime() hook as setDateTime()
        //! because the two are rendered together: the marker's visibility and the tooltip both
        //! depend on this value, and the tooltip is shared with the time label. Reuses
        //! dateTimeUpdated() rather than a new signal -- nothing needs to distinguish the two.
        void setEditedDateTime(const QDateTime& dt)
        {
            m_editedDateTime=dt;
            updateDateTime();
            emit dateTimeUpdated();
        }

        //! (Re)start the transient jump-to-message highlight: snaps to fully highlighted, holds
        //! for highlightHoldMs(), then fades to transparent over highlightFadeMs(). Safe to call
        //! again while already highlighted or fading -- restarts from full rather than stacking.
        //! Only an EXPLICIT jump (ChatMessages::jumpToMessage()) should ever call this -- see its
        //! own doc comment for why implicit jumps (jumpToDate()/jumpToFirstUnread()/
        //! jumpToEdge()/openLoad()) must not.
        //!
        //! @param quote When not empty, ALSO tints that text inside the body (or, failing that,
        //!  the comment) for the same hold+fade -- see AbstractChatMessageBody::highlightText().
        //!  @param quoteOffset is that call's `hintOffset`. A quote that is no longer found
        //!  leaves just the whole-row flash, exactly as with no quote at all.
        void startHighlight(const QString& quote={}, int quoteOffset=-1);

        //! Cancel any running/pending highlight immediately, with no fade.
        void clearHighlight();

    signals:

        void topSeparatorUpdated();
        void selectionModeUpdated();
        void selectionUpdated(bool selected);
        void firstInBatchUpdated();
        void lastInBatchUpdated();
        void contentVisibilityUpdated();
        void contentUpdated();
        void avatarVisibilityUpdated();

        void dateTimeUpdated();

        void clicked();
        void selectionModeRequested();

        //! The sender's avatar itself was clicked (not the message row) -- a host typically opens
        //! that sender's character node. Reachable either while the anchored avatar is visible
        //! (see setAvatarVisible()/ChatMessage::updateAvatarForced()) or via a floating copy of it
        //! (ChatFloatingAvatar, forwarded by ChatMessagesView::updateFloatingAvatar()) while the
        //! anchored one has scrolled out of the viewport.
        void avatarClicked();

        void selectorPositionChanged(bool);

    protected:

        virtual void updateTopSeparator()
        {}

        virtual void updateSelectionMode()
        {}

        virtual void updateSelection()
        {}

        virtual void updateFirstInBatch()
        {}

        virtual void updateLastInBatch()
        {}

        virtual void updateContentVisible()
        {}

        virtual void updateContent()
        {
        }

        //! Side-dependent half of updateContent() -- left/right ordering of avatar and bubble,
        //! and the bubble/avatar "right" style property. Split out so setAlignSent() (which may
        //! fire repeatedly, e.g. on every resize in AbstractChatMessagesView Auto mode) can
        //! re-run only this, not the whole of updateContent() (which re-runs setContent() and
        //! would stack duplicate ChatMessageContentWrapper connections -- see chatmessage.cpp).
        virtual void updateAlignment()
        {}

        virtual void updateAvatarVisible()
        {}

        virtual void updateDateTime()
        {}

        //! Rect the highlight paints into, in this widget's own coordinates -- defaults to the
        //! whole widget. ChatMessage overrides this to exclude its top separator band (the
        //! date/unread pill), see ChatMessage::highlightRect().
        virtual QRect highlightRect() const
        {
            return rect();
        }

    public:

        //! Self-check used by ChatMessagesView's delayed geometry audit: returns an empty string
        //! when this row's own geometry is consistent, otherwise a short description of the first
        //! inconsistency found (which check failed plus the measured numbers). Looks only for
        //! SHORTFALLS -- a widget smaller than what its own size hint asks for, or content reaching
        //! outside its frame -- because only those clip anything. A no-op default: a row type with
        //! nothing to verify reports no problem. Declared after every other virtual of this class
        //! on purpose (a new virtual goes last).
        virtual QString checkGeometry() const
        {
            return QString{};
        }

        //! Re-derives every cached size of this row from the current content and re-applies it,
        //! bottom-up. Called by the audit right after checkGeometry() reported a problem. A no-op
        //! default. Also declared last, see checkGeometry().
        virtual void repairGeometry()
        {}

    protected:

        void paintEvent(QPaintEvent* event) override;

    private:

        void ensureHighlightAnimation();
        void setHighlightFactor(qreal value);

        //! Recomputes m_right from the current m_direction/m_alignSent -- shared by
        //! setDirection() and setAlignSent(), neither of which relayouts on its own (see
        //! updateAlignment()).
        void updateRight() noexcept
        {
            m_right = (m_direction==Direction::Sent && m_alignSent==AlignSent::Right);
        }

        AbstractChatSeparator* m_topSeparator=nullptr;
        AbstractChatMessageContent* m_content=nullptr;
        bool m_selectionMode=false;
        bool m_selected=false;
        AlignSent m_alignSent=AlignSent::Left;
        Direction m_direction=Direction::Sent;
        bool m_firstInBatch=true;
        bool m_lastInBatch=true;
        bool m_firstInBatchApplied=false;
        bool m_lastInBatchApplied=false;
        bool m_contentVisible=true;
        bool m_avatarVisible=false;
        bool m_senderAvatarsAlways=false;

        bool m_blockSelectDetection=false;
        bool m_selectorPositionLeft=true;

        bool m_right=false;

        QDateTime m_dateTime;
        QDateTime m_editedDateTime;

        QColor m_highlightColor{0,0,0};
        qreal m_highlightOpacity=0.05;
        int m_highlightHoldMs=400;
        int m_highlightFadeMs=1200;
        int m_highlightEasingCurveType=6; // QEasingCurve::OutCubic
        qreal m_highlightFactor=0.0;
        QVariantAnimation* m_highlightAnim=nullptr;
        SingleShotTimer* m_highlightHoldTimer=nullptr;

        //! Which content section currently carries the text-range tint startHighlight() placed,
        //! so setHighlightFactor() keeps driving it (and clearHighlight() removes it).
        enum class TextHighlightSection : int
        {
            None,
            Body,
            Comment
        };
        TextHighlightSection m_textHighlightSection=TextHighlightSection::None;
};

class UISE_DESKTOP_EXPORT AbstractChatMessageText : public AbstractChatMessageBody
{
    Q_OBJECT

    Q_PROPERTY(int maxBubbleWidth READ maxBubbleWidth WRITE setMaxBubbleWidth)

    //! QSS: qproperty-mentionsEnabled: true; -- see setMentionsEnabled() (task-message-
    //! formatting-plan.md, Stage 6).
    Q_PROPERTY(bool mentionsEnabled READ isMentionsEnabled WRITE setMentionsEnabled)

    //! QSS: qproperty-emojiEnabled: true; -- see setEmojiEnabled().
    Q_PROPERTY(bool emojiEnabled READ isEmojiEnabled WRITE setEmojiEnabled)

    //! QSS: qproperty-emojiOnlySize: 64; -- see setEmojiOnlySize().
    Q_PROPERTY(int emojiOnlySize READ emojiOnlySize WRITE setEmojiOnlySize)

    //! QSS: qproperty-emojiOnlyMaxCount: 3; -- see setEmojiOnlyMaxCount().
    Q_PROPERTY(int emojiOnlyMaxCount READ emojiOnlyMaxCount WRITE setEmojiOnlyMaxCount)

    public:

        constexpr static const int DefaultMaxBubbleWidth=600;

        //! Pixel size of each emoji in a message that is nothing but emoji. Roughly three times
        //! a default text line, which is what makes such a message read as a gesture rather than
        //! as a sentence -- the convention every messenger with this feature follows.
        constexpr static const int DefaultEmojiOnlySize=64;

        //! Matches MarkdownRenderOptions::emojiOnlyMaxCount's own default.
        constexpr static const int DefaultEmojiOnlyMaxCount=3;

        using AbstractChatMessageBody::AbstractChatMessageBody;

        virtual void loadText(const QString& text, TextFormat format=TextFormat::Markdown) =0;

        virtual void clearText() =0;

        //! Hard cap on the width of rendered text, regardless of how much room the view offers --
        //! long lines are hard to read in a wide window. 0 disables the cap. Settable from QSS
        //! via qproperty-maxBubbleWidth (see chat.qss). A plain setter like
        //! AbstractChatMessageBottom::setRowMinWidth(): changing it after the first layout
        //! takes effect on the next negotiation pass, or immediately via
        //! chatContent()->renegotiateBubbleWidth().
        void setMaxBubbleWidth(int width) noexcept
        {
            m_maxBubbleWidth=width;
        }

        int maxBubbleWidth() const noexcept
        {
            return m_maxBubbleWidth;
        }

        /**
         * @brief Whether this body recognizes `whitem-mention:` anchors in Markdown content
         *  (task-message-formatting-plan.md, Stage 6). Default FALSE.
         *
         * When on, loadText()'s Markdown branch renders with a CALLER-SUPPLIED COPY of
         * MarkdownRenderOptions::allowedLinkSchemes with mentionUrlScheme() appended -- the
         * shipped DEFAULT list is never touched, so a plain markdownToHtml(src) call anywhere
         * else still rejects the scheme.
         *
         * A non-virtual setter consulted by the EXISTING loadText(), deliberately NOT a new
         * parameter on the pure-virtual loadText() above -- that would be an API/ABI break for
         * every subclass, in and out of tree. Same arrangement ChatMessageTextBrowser's
         * linkColor/linkUnderline already use (configured through a setter, not through
         * loadText()'s own arguments).
         *
         * Reactive rather than a load-time-only gate: the implementation hook below re-renders
         * content already showing, so a qproperty- value arriving from QSS after loadText() has
         * already run still takes effect (same reasoning as
         * ChatMessageTextBrowser::setSyntaxHighlightingEnabled()).
         */
        void setMentionsEnabled(bool enable)
        {
            auto changed=(m_mentionsEnabled!=enable);
            m_mentionsEnabled=enable;
            if (changed)
            {
                updateMentionsEnabled();
            }
        }

        bool isMentionsEnabled() const noexcept
        {
            return m_mentionsEnabled;
        }

        /**
         * @brief Optional host hook resolving a PLAIN "@username" mention into a clickable
         *  anchor -- see MarkdownRenderOptions::extraLinkify's own doc comment, including its
         *  TRUST BOUNDARY warning (the callback's returned HTML is inserted verbatim, never
         *  checked against allowedLinkSchemes or anything else this body's own sanitization
         *  otherwise applies).
         *
         * Threaded through to the SAME options object setMentionsEnabled() builds, but
         * independent of it: a host may want extraLinkify for bare-domain detection with
         * mentions off, or mentions (the explicit `[Title](whitem-mention:uid)` anchor form) with
         * no extraLinkify at all. Making MessageEditor::insertMentionText()'s PLAIN "@username"
         * form clickable in THIS body needs both set together -- mentionsEnabled to allow the
         * `whitem-mention:` scheme at all, extraLinkify to actually recognize the bare text and
         * turn it into one, since a generic renderer with no character directory cannot do that
         * resolution on its own.
         *
         * A plain setter, not a Q_PROPERTY: a std::function is not a registered Qt metatype and
         * has no QSS representation, same reasoning as AbstractMessageEditor::
         * setContextMenuHandler(). Reactive like setMentionsEnabled(), via the same-shaped
         * updateExtraLinkify() hook below.
         */
        void setExtraLinkify(std::function<QString(const QString&)> hook)
        {
            m_extraLinkify=std::move(hook);
            updateExtraLinkify();
        }

        /**
         * @brief Whether emoji in this body's text render as icon-pack images.
         *
         * With this on, both an "whitem-emoji:" markdown image and a literal emoji CHARACTER
         * become an inline `<img>` sized to the current text, and a message that is nothing but
         * one to three emoji renders them large in a single row (emojiOnlySize below). An icon
         * that is not registered locally degrades to the emoji character, never to a broken
         * image.
         *
         * Default false, and reactive, on exactly the reasoning setMentionsEnabled() above
         * spells out. Only the TextFormat::Markdown branch consults it -- a Plain message keeps
         * rendering as plain text, deliberately.
         */
        void setEmojiEnabled(bool enable)
        {
            auto changed=(m_emojiEnabled!=enable);
            m_emojiEnabled=enable;
            if (changed)
            {
                updateEmojiEnabled();
            }
        }

        bool isEmojiEnabled() const noexcept
        {
            return m_emojiEnabled;
        }

        //! Pixel size of each image in a "nothing but emoji" message -- see setEmojiEnabled()
        //! and MarkdownRenderOptions::emojiOnlySize. Reactive, like the flag itself.
        void setEmojiOnlySize(int size)
        {
            auto changed=(m_emojiOnlySize!=size);
            m_emojiOnlySize=size;
            if (changed)
            {
                updateEmojiEnabled();
            }
        }

        int emojiOnlySize() const noexcept
        {
            return m_emojiOnlySize;
        }

        //! Upper bound on how many emoji make a message "nothing but emoji" -- see
        //! setEmojiEnabled() and MarkdownRenderOptions::emojiOnlyMaxCount, which this mirrors.
        //! Reactive, like emojiOnlySize() above -- both feed the SAME re-render.
        void setEmojiOnlyMaxCount(int count)
        {
            auto changed=(m_emojiOnlyMaxCount!=count);
            m_emojiOnlyMaxCount=count;
            if (changed)
            {
                updateEmojiEnabled();
            }
        }

        int emojiOnlyMaxCount() const noexcept
        {
            return m_emojiOnlyMaxCount;
        }

    protected:

        //! Clamp a negotiation budget by maxBubbleWidth(), pass-through when the cap is disabled.
        int clampToMaxBubbleWidth(int width) const noexcept
        {
            return (m_maxBubbleWidth>0 && width>m_maxBubbleWidth) ? m_maxBubbleWidth : width;
        }

        //! Reacts to setMentionsEnabled() -- an implementation re-renders its current content
        //! from whatever source it cached. No default behaviour.
        virtual void updateMentionsEnabled() {}

        //! What an implementation's loadText() should thread into its own MarkdownRenderOptions::
        //! extraLinkify. May be null (the default) -- callers must check before calling it.
        const std::function<QString(const QString&)>& extraLinkify() const noexcept
        {
            return m_extraLinkify;
        }

        //! Reacts to setExtraLinkify() -- an implementation re-renders its current content from
        //! whatever source it cached. No default behaviour.
        virtual void updateExtraLinkify() {}

        //! Reacts to setEmojiEnabled()/setEmojiOnlySize() -- an implementation re-renders its
        //! current content from whatever source it cached. No default behaviour.
        virtual void updateEmojiEnabled() {}

    public:

        /**
         * @brief Re-render the current content from the source it was last loaded from.
         *
         * Needed because the usual cheap path for a style change replays the ALREADY RENDERED
         * html, which has the old pixel sizes baked into its emoji `<img>` tags -- correct for a
         * colour change, wrong for a FONT change, where the emoji would stay at the previous
         * text's size while the text around them moved. A re-render is the only way to pick up a
         * new size. No default behaviour.
         */
        virtual void reloadFromSource() {}

    protected:

    private:

        int m_maxBubbleWidth=DefaultMaxBubbleWidth;
        bool m_mentionsEnabled=false;
        std::function<QString(const QString&)> m_extraLinkify;
        bool m_emojiEnabled=false;
        int m_emojiOnlySize=DefaultEmojiOnlySize;
        int m_emojiOnlyMaxCount=DefaultEmojiOnlyMaxCount;
};

class UISE_DESKTOP_EXPORT AbstractChatMessageSelector : public WidgetQFrame
{
    Q_OBJECT

    public:

        using WidgetQFrame::WidgetQFrame;

        virtual bool isChecked() const =0;

    public slots:

        virtual void setChecked(bool enable) =0;

        void toggle()
        {
            setChecked(!isChecked());
        }

    signals:

        void toggled(bool checked);
};

inline void AbstractChatMessageChild::setChatMessage(AbstractChatMessage* chatMessage)
{
    // Deliberately does NOT reparent onto chatMessage. It used to, and every single caller then
    // had to undo it -- ChatMessageContent::updateWidgets() by re-adding the section to its own
    // layout, ChatSeparator::doInsertSection() likewise, ChatMessageComment/ChatMessageFiles::
    // updateChatMessage() likewise, and ChatMessageImages::updateChatMessage()/ensureComment()
    // with an explicit setParent(this). So the widget was moved up to the message and straight
    // back down again, and with an app-wide stylesheet each of those moves runs
    // QWidgetPrivate::inheritStyle() over the widget's whole descendant subtree, re-polishing
    // every widget in it against the QSS. Profiling put the pointless round trip at ~7% of total
    // process CPU while loading a chat.
    //
    // Widgets are created under the parent they belong to (see ui::ChatMessage::doInit(), which
    // builds every section under the content) and put into their final layout by the caller, so
    // this setter now only records the association it is named for.
    m_chatMessage=chatMessage;
    updateChatMessage();
}

}

#endif // UISE_DESKTOP_ABSTRACTCHATMESSAGE_HPP
