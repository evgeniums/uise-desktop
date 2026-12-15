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

/** @file uise/desktop/chatmessagesview.hpp
*
*  Declares ChatMessagesView.
*
*/

/****************************************************************************/

#ifndef UISE_DESKTOP_CHATMESSAGESVIEW_HPP
#define UISE_DESKTOP_CHATMESSAGESVIEW_HPP

#include <optional>
#include <functional>
#include <chrono>
#include <deque>
#include <unordered_map>

#include <QBoxLayout>
#include <QShortcut>

#include <uise/desktop/uisedesktop.hpp>
#include <uise/desktop/utils/enums.hpp>
#include <uise/desktop/chatenums.hpp>
#include <uise/desktop/utils/singleshottimer.hpp>
#include <uise/desktop/frame.hpp>
#include <uise/desktop/roundedimage.hpp>
#include <uise/desktop/flyweightlistitem.hpp>
#include <uise/desktop/flyweightlistview.hpp>
#include <uise/desktop/abstractchatmessage.hpp>
#include <uise/desktop/chatdatesubtitle.hpp>
#include <uise/desktop/chatfloatingavatar.hpp>
#include <uise/desktop/historyfloor.hpp>

// Written as the literal namespace, not the UISE_DESKTOP_NAMESPACE_BEGIN macro: lupdate cannot expand a macro-opened
// namespace, so it records tr() calls in this file under an unqualified context that does not
// match what moc (a real preprocessor) resolves at runtime -- translations for every string here
// would silently stay in English. Do not revert to the macro form. See task-localization-framework.md.
namespace uise {

template <typename BaseMessageT, typename Traits>
class ChatMessagesViewItem : public BaseMessageT
{
    public:

        using Id=typename Traits::Id;
        using SortValue=typename Traits::SortValue;

        explicit ChatMessagesViewItem(QWidget* parent=nullptr) :
            BaseMessageT(parent),
            m_ui(nullptr),
            m_msg(this)
        {}

        AbstractChatMessage* ui() override
        {
            return m_ui;
        }

        AbstractChatMessage* widget() const
        {
            return m_ui;
        }

        BaseMessageT* msg()
        {
            return m_msg;
        }

        const BaseMessageT* msg() const
        {
            return m_msg;
        }

        //! The date section of the row, set by ChatMessagesView::adjustMessageList() (chatSectionDates()): the later of the date of
        //! the message and the section of the row above, so that the dates of a view never go back when the server's times and
        //! the order of the rows disagree (around midnight). The date separator, the click on it and the floating date use it.
        void setSectionDate(const QDate& date)
        {
            m_sectionDate=date;
        }

        //! The date section of the row; the date of the message itself while none is set.
        QDate sectionDate() const
        {
            return m_sectionDate.isValid() ? m_sectionDate : m_msg->dateTime().date();
        }

        void setDateSeparatorVisible(bool enable, bool withYear=false);

        bool isDateSeparatorVisible() const
        {
            return m_dtSepVisible;
        }

        void setUnreadSeparatorVisible(bool enable, const QString& text={});

        bool isUnreadSeparatorVisible() const
        {
            return m_unreadSepVisible;
        }

        bool isTopSeparatorVisible() const
        {
            return isDateSeparatorVisible() || isUnreadSeparatorVisible() || isBoundaryVisible() || isFloorVisible();
        }

        //! The boundary of the history the device holds (AbstractChatSeparatorSection::TypeBoundary), above this message: the text
        //! says what it is, `clickable` makes it a button (its click calls the callback below). Re-applied to every loaded row by
        //! ChatMessagesView::adjustMessageList(), like the date separator.
        void setBoundaryVisible(bool enable, const QString& text={}, bool clickable=false);

        bool isBoundaryVisible() const
        {
            return m_boundarySepVisible;
        }

        //! The history floor line (AbstractChatSeparatorSection::TypeFloor), above this message: a plain, not clickable line. Re-applied
        //! to every loaded row by ChatMessagesView::adjustMessageList(), like the boundary.
        void setFloorVisible(bool enable, const QString& text={});

        bool isFloorVisible() const
        {
            return m_floorSepVisible;
        }

        using BoundaryClickedCb=std::function<void ()>;

        void setBoundaryClickedCb(BoundaryClickedCb cb)
        {
            m_boundaryClickedCb=std::move(cb);
        }

        //! Invoked when the date separator's pill is clicked. Args: the message's local date,
        //! and the global position of the pill's bottom-left corner (an anchor point for a
        //! popup, see FloatingDialogFrame::popupAt()).
        using DateSectionClickedCb=std::function<void (const QDate& date, const QPoint& globalAnchorPos)>;

        void setDateSectionClickedCb(DateSectionClickedCb cb)
        {
            m_dateSectionClickedCb=std::move(cb);
        }

    protected:

        Widget* doCreateActualWidget(QWidget* parent) override;

    private:

        AbstractChatMessage* m_ui;
        BaseMessageT* m_msg;
        QDate m_sectionDate;
        bool m_dtSepVisible=false;
        bool m_unreadSepVisible=false;
        bool m_boundarySepVisible=false;
        bool m_floorSepVisible=false;
        DateSectionClickedCb m_dateSectionClickedCb;
        BoundaryClickedCb m_boundaryClickedCb;
};

template <typename BaseMessageT, typename Traits>
struct ChatMessagesViewItemTraits : public FlyweightListItemTraits<ChatMessagesViewItem<BaseMessageT,Traits>*,
                                                              AbstractChatMessage,
                                                              typename BaseMessageT::SortValue,
                                                              typename BaseMessageT::Id>
{
    using Item=ChatMessagesViewItem<BaseMessageT,Traits>;

    static auto sortValue(const Item* item) noexcept
    {
        return item->sortValue();
    }

    static auto widget(Item* item) noexcept
    {
        return item->ui();
    }

    static auto id(const Item* item)
    {
        return item->id();
    }
};

template <typename BaseMessageT, typename Traits>
using ChatMessageViewItemWrapper=FlyweightListItem<ChatMessagesViewItemTraits<BaseMessageT,Traits>>;

template <typename BaseMessageT, typename Traits>
using ChatMessagesViewWidget=FlyweightListView<ChatMessageViewItemWrapper<BaseMessageT,Traits>>;

class UISE_DESKTOP_EXPORT AbstractChatMessagesView : public QFrame
{
    Q_OBJECT

    //! Auto-mode threshold (px): once this view is wider than this, own (sent) messages move to
    //! the left so they line up with received ones, instead of drifting toward the far edge of a
    //! wide window -- see setAlignSentMode()/updateEffectiveAlignSent(). 0 means Auto never
    //! flips (equivalent to Right). Settable from QSS via qproperty-alignSentLeftWidth.
    Q_PROPERTY(int alignSentLeftWidth READ alignSentLeftWidth WRITE setAlignSentLeftWidth)

    //! Cap on an individual message bubble's own width. Independent of this view's width (no
    //! longer capped itself, see chat.qss) -- without this a bubble/image album would grow to
    //! fill an arbitrarily wide window. 0 keeps the historical fallback: ChatMessagesView samples
    //! the first built message's own QSS maximumWidth() instead. Settable from QSS via
    //! qproperty-maxMessageWidth.
    Q_PROPERTY(int maxMessageWidth READ maxMessageWidth WRITE setMaxMessageWidth)

    public:

        constexpr static const int MouseMoveDetectDelta=10;

        explicit AbstractChatMessagesView(QWidget* parent=nullptr) : QFrame(parent)
        {
            setAttribute(Qt::WA_StyledBackground, true);
        }

        QString unreadSeparatorTitle() const { return tr("Unread messages"); }

        //! Position of own (sent) messages -- app-settings-driven, see whitemdesktop's
        //! Appearance node ("Position of my messages"). Auto resolves to Left/Right depending on
        //! this view's own width vs. alignSentLeftWidth(); Left/Right are unconditional.
        //! Defined at namespace scope as ChatAlignSentMode (uise/desktop/chatenums.hpp) so that
        //! code needing only this enum need not include this whole header; aliased here under
        //! its historical name.
        using AlignSentMode=ChatAlignSentMode;

        //! No-op if unchanged. Otherwise re-evaluates effectiveAlignSent() immediately (safe to
        //! call from ordinary app code -- unlike the QSS-driven properties below, this is never
        //! invoked from inside QStyle::polish()).
        void setAlignSentMode(AlignSentMode mode)
        {
            if (m_alignSentMode==mode)
            {
                return;
            }
            m_alignSentMode=mode;
            updateEffectiveAlignSent();
        }

        AlignSentMode alignSentMode() const noexcept
        {
            return m_alignSentMode;
        }

        //! Minutes of silence between two same-sender messages before adjustMessageList() starts a
        //! new batch for the later one, in addition to the existing sender-change/separator splits.
        //! 0 (the default) disables time-based splitting entirely -- app code (or a stored user
        //! setting) opts in. No-op if unchanged; otherwise emits batchGapMinutesChanged(), which
        //! ChatMessagesView connects to a re-sweep of already-loaded messages.
        void setBatchGapMinutes(int minutes)
        {
            if (m_batchGapMinutes==minutes)
            {
                return;
            }
            m_batchGapMinutes=minutes;
            emit batchGapMinutesChanged();
        }

        int batchGapMinutes() const noexcept
        {
            return m_batchGapMinutes;
        }

        //! Group-chat mode: an incoming batch's own avatar is forced visible on its last message
        //! regardless of effectiveAlignSent() -- see AbstractChatMessage::setSenderAvatarsAlways()'s
        //! own doc comment for why. False (the default) reproduces the historical
        //! effectiveAlignSent()-only avatar policy bit for bit. No-op if unchanged; otherwise emits
        //! senderAvatarsAlwaysChanged(), which ChatMessagesView connects to a sweep over every
        //! already-loaded message (applySenderAvatarsAlwaysToMessages()) and to blocking the
        //! floating avatar for the duration of that sweep, exactly as batchGapMinutesChanged() and
        //! effectiveAlignSentChanged() already do for their own sweeps.
        void setSenderAvatarsAlways(bool enable)
        {
            if (m_senderAvatarsAlways==enable)
            {
                return;
            }
            m_senderAvatarsAlways=enable;
            emit senderAvatarsAlwaysChanged();
        }

        bool senderAvatarsAlways() const noexcept
        {
            return m_senderAvatarsAlways;
        }

        //! The side sent messages currently resolve to, given alignSentMode() and (in Auto mode)
        //! this view's own width vs. alignSentLeftWidth(). ChatMessagesView::makeMessage() reads
        //! this for every newly built message; effectiveAlignSentChanged() drives re-applying it
        //! to messages already on screen.
        AbstractChatMessage::AlignSent effectiveAlignSent() const noexcept
        {
            return m_effectiveAlignSent;
        }

        int alignSentLeftWidth() const noexcept
        {
            return m_alignSentLeftWidth;
        }

        //! Q_PROPERTY writer -- called by Qt's style engine during polish, so this only stores
        //! the value. The next resizeEvent() (always imminent -- see FlyweightListView_p::
        //! setupUi()'s own QTimer::singleShot(0,...)) calls updateEffectiveAlignSent(), which
        //! picks it up; there is nothing to relayout synchronously here.
        void setAlignSentLeftWidth(int value) noexcept
        {
            m_alignSentLeftWidth=value;
        }

        int maxMessageWidth() const noexcept
        {
            return m_maxMessageWidth;
        }

        //! Q_PROPERTY writer -- same polish-time contract as setAlignSentLeftWidth(). Purely
        //! passive: ChatMessagesView::messageContentWidth() reads it on demand, nothing to
        //! recompute eagerly.
        void setMaxMessageWidth(int value) noexcept
        {
            m_maxMessageWidth=value;
        }

    signals:

        void reloadRequested();
        void selectionModeToggled(bool enable);
        void selectedCountChanged(size_t count);
        void copySelectedRequested();
        void viewportUpdated();

        /**
         * @brief The boundary of the history the device holds was clicked (ChatMessagesView::setTopBoundary(), setGapBoundary()).
         * @param gap true for the boundary of a gap in the middle of the history, false for the one at the top.
         */
        void boundaryClicked(bool gap);

        /**
         * @brief The view lost its last row or got its first (a chat whose every message is hidden has an empty view, and the owner
         * shows the history floor in its place, ChatMessagesView::setHistoryFloor()).
         */
        void emptyChanged(bool empty);

        /**
         * @brief A date pill was clicked -- either an inline separator's date section or the
         *  floating ChatDateSubtitle.
         * @param date Local date the pill displays.
         * @param globalAnchorPos Global position of the pill's bottom-left corner.
         *
         * The view itself does nothing with this; an embedder is expected to open a date
         * picker anchored at globalAnchorPos and jump the history to the chosen date.
         */
        void dateSectionClicked(const QDate& date, const QPoint& globalAnchorPos);

        //! effectiveAlignSent() flipped -- either setAlignSentMode() changed it, or (in Auto
        //! mode) a resizeEvent()'s updateEffectiveAlignSent() call resolved it differently.
        //! ChatMessagesView connects this to a sweep over every already-loaded message.
        void effectiveAlignSentChanged();

        //! batchGapMinutes() changed. ChatMessagesView connects this to a re-sweep (readjustList())
        //! of every already-loaded message, so a live settings change re-flows batches immediately.
        void batchGapMinutesChanged();

        //! senderAvatarsAlways() changed. ChatMessagesView connects this to
        //! applySenderAvatarsAlwaysToMessages(), the sender-avatar-mode sibling of
        //! effectiveAlignSentChanged()'s own sweep.
        void senderAvatarsAlwaysChanged();

    protected:

        //! True when `later` is far enough after `earlier` to start a new batch, given the current
        //! batchGapMinutes(). Always false when time splitting is off (batchGapMinutes()<=0) or
        //! either timestamp is invalid -- used by ChatMessagesView::adjustMessageList() alongside
        //! the existing sameSender() check.
        bool batchGapExceeded(const QDateTime& earlier, const QDateTime& later) const
        {
            if (m_batchGapMinutes<=0 || !earlier.isValid() || !later.isValid())
            {
                return false;
            }
            return earlier.secsTo(later) > static_cast<qint64>(m_batchGapMinutes)*60;
        }

        //! Re-evaluates effectiveAlignSent() from the current alignSentMode()/width()/
        //! alignSentLeftWidth(). Returns true (having already emitted effectiveAlignSentChanged())
        //! only if the resolved side actually changed -- ChatMessagesView::resizeEvent() calls
        //! this on every resize and only re-sweeps messages when it returns true.
        bool updateEffectiveAlignSent()
        {
            auto resolved=AbstractChatMessage::AlignSent::Right;
            switch (m_alignSentMode)
            {
                case(AlignSentMode::Left):
                    resolved=AbstractChatMessage::AlignSent::Left;
                    break;

                case(AlignSentMode::Right):
                    resolved=AbstractChatMessage::AlignSent::Right;
                    break;

                case(AlignSentMode::Auto):
                default:
                    resolved=(m_alignSentLeftWidth>0 && width()>m_alignSentLeftWidth)
                                 ? AbstractChatMessage::AlignSent::Left
                                 : AbstractChatMessage::AlignSent::Right;
                    break;
            }

            if (resolved==m_effectiveAlignSent)
            {
                return false;
            }
            m_effectiveAlignSent=resolved;
            emit effectiveAlignSentChanged();
            return true;
        }

    private:

        AlignSentMode m_alignSentMode=AlignSentMode::Auto;
        AbstractChatMessage::AlignSent m_effectiveAlignSent=AbstractChatMessage::AlignSent::Right;
        int m_alignSentLeftWidth=0;
        int m_maxMessageWidth=0;
        int m_batchGapMinutes=0;
        bool m_senderAvatarsAlways=false;
};

template <typename BaseMessageT, typename Traits>
class ChatMessagesView : public AbstractChatMessagesView
{
    public:

        using Data=typename Traits::Data;
        using Message=ChatMessagesViewItem<BaseMessageT,Traits>;

        using Id=typename Traits::Id;
        using SortValue=typename Traits::SortValue;

        using MessageBuilder=std::function<Message* (const Data& data, QWidget* parent)>;
        using FuncItemsRequested=std::function<void (const SortValue& start, size_t maxCount, Direction direction)>;

        using MessageHandler=std::function<bool (Message*)>;

        explicit ChatMessagesView(QWidget* parent=nullptr);

        ~ChatMessagesView();

        ChatMessagesView(const ChatMessagesView&)=delete;
        ChatMessagesView(ChatMessagesView&&)=delete;
        ChatMessagesView& operator=(const ChatMessagesView&)=delete;
        ChatMessagesView& operator=(ChatMessagesView&&)=delete;

        ChatMessagesViewWidget<BaseMessageT,Traits>* listView()
        {
            return m_listView;
        }

        const ChatMessagesViewWidget<BaseMessageT,Traits>* listView() const
        {
            return m_listView;
        }

        void setSelectionMode(bool enable);

        bool isSelectionMode() const noexcept
        {
            return m_selectionMode;
        }

        void clearOtherContentsSelection(const Id& excludeId={});

        void setOnItemsRequested(FuncItemsRequested handler)
        {
            m_onItemsRequested=handler;
        }

        void setMessageBuilder(MessageBuilder messageBuilder)
        {
            m_messageBuilder=messageBuilder;
        }

        //! Recompute date separators, unread separator and batch (first/last) flags over `messages`
        //! merged with everything already loaded. The oldest item of the merged list only gets a
        //! date separator and counts as first-in-batch (sender header) once the start of history
        //! is known: until then an older prefetch may still prove them wrong, and showing them
        //! early makes them flicker away. `startReached` says whether the start is known -- load
        //! paths pass it explicitly because their markers are not set yet at this point; nullopt
        //! reads it from the list (FlyweightListView::isBeginLoaded()).
        void adjustMessageList(std::vector<Message*>& messages, std::optional<bool> startReached=std::nullopt);

        //! `wasRequestedMaxCount` is the item count the caller asked for (0 if unknown): a shorter
        //! result means the loaded window starts at the true beginning of the history.
        //!
        //! With `fillViewportOnly`, only the NEWEST items needed to cover the viewport (plus half
        //! a screen) are built, newest first, measuring each bubble as it goes; the older rest of
        //! `items` is left unloaded so the caller can prepend it later via
        //! insertContinuousMessages(..., Direction::HOME, false) -- e.g. a few per event-loop
        //! turn, so a chat opens without building the whole window before the first paint. Falls
        //! back to loading everything while the viewport has no usable size yet.
        //!
        //! @return How many of the newest items were loaded (items.size() when all of them were).
        size_t loadMessages(const std::vector<Data>& items, int wasRequestedMaxCount=0, bool fillViewportOnly=false);

        //! `fillViewportOnly` applies to a `jumpToEnd` reload only, exactly as loadMessages()'
        //! does. Returns how many of the newest items were loaded (items.size() when all were).
        size_t insertContinuousMessages(const std::vector<Data>& items, int wasRequestedMaxCountoverride, Direction wasRequestedDirection=Direction::END, bool jumpToEnd=true, bool fillViewportOnly=false);

        //! Replace the whole list with a window centred on an arbitrary anchor (not necessarily
        //! an edge), then scroll to it. `minSortValue`/`maxSortValue` are the "is there more data
        //! beyond this window" markers the flyweight list uses for prefetch/jumpToEdge -- unlike
        //! loadMessages() (always an edge-anchored load), a mid-list window can't infer them from
        //! `items` alone, so the caller must supply them explicitly. `offset` is forwarded to
        //! scrollToItem() as-is (0 aligns anchorId's leading edge with the viewport's top).
        //!
        //! With `fillViewportOnly`, only the items around the anchor that cover the viewport are
        //! built, outward from it: the anchor and newer ones until the screen below its top (plus
        //! half a screen) is covered, then older ones for `offset` plus half a screen above it --
        //! more when the newer side runs out, since the view then scrolls up to its end. The rest
        //! is left unloaded for the caller to prepend/append later through
        //! insertContinuousMessages(). The markers are applied as given, so the flyweight list
        //! keeps asking for rows on a side that was only partly built. Falls back to loading
        //! everything when the viewport has no usable size yet or `anchorId` is not in `items`.
        //!
        //! @return The [first,last) index range of `items` that was loaded.
        std::pair<size_t,size_t> loadMessagesAround(const std::vector<Data>& items, const Id& anchorId,
                                                    const SortValue& minSortValue, const SortValue& maxSortValue,
                                                    int offset=0, bool fillViewportOnly=false);

        //! Scroll to a message already present in the loaded window. False if `id` isn't loaded
        //! (this never fetches -- the caller must have loaded a window containing it first, e.g.
        //! via loadMessagesAround()).
        bool scrollToMessage(const Id& id, int offset=0);

        //! The scrollToMessage() offset that reproduces the message's current on-screen position
        //! (see FlyweightListView::itemViewOffset()). nullopt if `id` isn't loaded.
        std::optional<int> messageViewOffset(const Id& id) const;

        //! Scroll so that one edge of a message already present in the loaded window aligns with
        //! the corresponding edge of the viewport -- the message's own top for Direction::HOME,
        //! its own bottom for Direction::END. Same never-fetches contract as scrollToMessage().
        //! Meant for "go to message beginning/end" navigation on a message taller than the
        //! viewport -- see messageFitsViewport().
        bool scrollToMessageEdge(const Id& id, Direction direction);

        //! Whether a message already present in the loaded window is no taller than the
        //! viewport. False if `id` isn't loaded.
        bool messageFitsViewport(const Id& id) const;

        //! Start the transient jump-to-message highlight (see AbstractChatMessage::
        //! startHighlight()) on a message already present in the loaded window. False if `id`
        //! isn't loaded -- same never-fetches contract as scrollToMessage(). Any previously
        //! highlighted message is cleared first, so at most one row is ever lit at a time.
        //! `quote`/`quoteOffset` are forwarded to AbstractChatMessage::startHighlight(): when
        //! `quote` is not empty, that text inside the message is tinted too (best-effort).
        bool highlightMessage(const Id& id, const QString& quote={}, int quoteOffset=-1);

        /**
         * @brief Scroll a message already in the loaded window so a quoted fragment inside it is
         *  visible -- for a message taller than the viewport, whose quote may sit off-screen
         *  after the jump that landed on its top.
         * @param quote Text to bring into view; `quoteOffset` is its search hint, see
         *  AbstractChatMessageBody::selectText().
         * @return Whether the view was scrolled. False when the message isn't loaded, the quote
         *  isn't found, or it is already fully visible (the view never moves needlessly).
         *
         * The fragment's first line lands a quarter of the way down the viewport -- some context
         * above it -- but never above the message's own top. A fragment taller than the viewport
         * is aligned the same way, so its start is what shows.
         */
        bool revealMessageQuote(const Id& id, const QString& quote, int quoteOffset=-1);

        void clear();

        void insertMessage(const Data& item);

        //! Update a message already present in the loaded window in place -- swap its data and
        //! repaint only what changed -- instead of destroying and re-inserting its widget.
        //! No-op if `item`'s id isn't loaded.
        //!
        //! `fields` is forwarded verbatim to BaseMessageT::updateData() and is deliberately a
        //! deduced template parameter: which fields exist, and which of them a widget can
        //! repaint without being rebuilt, is entirely the message type's business, not this
        //! view's. Passing the caller's own narrowed mask (rather than letting updateData()
        //! fall back to its "everything" default) is what keeps an update that only changed,
        //! say, a status icon from also re-running the expensive repaint paths.
        template <typename FieldsT>
        void updateMessage(const Data& item, FieldsT fields);

        void replaceMessage(const Id& replaceId, const Data& newItem);
        void removeMessage(const Id& id);
        void reorderMessage(const Id& id);

        //! Jump to an edge of the message list -- exactly what clicking the JumpEdge control
        //! does, including its fetch-if-the-loaded-window-is-not-the-true-edge fallback (through
        //! this view's own RequestEndCb/RequestHomeCb -> onJumpRequested()). See
        //! FlyweightListView::jumpToEdge()'s own doc comment; use scrollToEdge() instead for a
        //! purely visual scroll within what is already loaded.
        void jumpToEdge(Direction direction);

        //! True when a message with this sort value, appended now, would land across a gap: the
        //! window has a last item, that item is before `value`, and the window does not reach the
        //! true end of the chat (see FlyweightListView::isEndLoaded()) -- e.g. the newest rows were
        //! evicted while the user scrolled far up. Appending such a message would make the window
        //! look complete (doInsertMessage() raises the max marker to it) and hide everything in the
        //! gap until a reload; the owner should skip the insert and let a jump/prefetch fetch it.
        //! `value` must be in the same key as the view items' own sortValue(). False for an empty list.
        bool isBeyondUnloadedTail(const SortValue& value) const;

        //! True when the window reaches the true end of the chat: see FlyweightListView::isEndLoaded().
        bool isEndLoaded() const;

        //! True unless some loaded messages are not drawn: see FlyweightListView::isStructurallyConsistent().
        //! An owner about to scroll locally to a message it already holds should reload instead when
        //! this is false.
        bool isStructurallyConsistent() const;

        //! Reopen the end of the window when its max marker is pinned below `value`, the sort value of
        //! a message the owner knows exists (e.g. a live message that a load replaced with an older
        //! snapshot). This covers a window that already reaches the pinned end and one that has yet
        //! to reach it through further inserts: either way the marker would stop the prefetch
        //! before `value`. Afterwards the prefetch and jumpToEdge(END) fetch after the last message
        //! instead of treating the window as complete. `value` must be in the same key as the view
        //! items' own sortValue(). Returns true if it reopened the end; false for an empty list, a
        //! marker that is not set, or a marker not below `value`.
        bool unpinEndBelow(const SortValue& value);

        Message* message(const Id& id) const;

        std::vector<Data> selectedMessages() const;

        SortValue lastViewportSortValue() const;

        Id lastViewportSeqId() const;

        //! Counterpart to lastViewportSortValue() -- the sort value of the FIRST (topmost)
        //! message currently visible in the viewport, not merely loaded. Together the two give
        //! the closed range [firstViewportSortValue(),lastViewportSortValue()] of what the user
        //! can actually see right now, as opposed to "has the user scrolled at least this far"
        //! (which lastViewportSortValue() alone answers, and is what markRead()-style "scrolled
        //! past counts as read" logic wants -- a caller that instead needs true on-screen
        //! membership, e.g. whitemdesktop's unseen-reaction jump control, needs both ends).
        SortValue firstViewportSortValue() const;

        void setUnreadMessageCount(const QString& count);

        /**
         * @brief The history of the chat is not complete: older messages than the oldest loaded one exist, the owner is getting them.
         *
         * While set, a short or empty fetch toward the beginning does NOT mean the start of the chat is reached: the view never pins
         * the "start reached" marker (so the oldest row gets no date separator and no sender header yet) and keeps asking its owner for
         * older items. The owner clears it when the chat is complete, and then asks the view for one more fetch toward the beginning to
         * let it pin the marker.
         */
        void setHistoryIncomplete(bool enable);

        bool isHistoryIncomplete() const noexcept
        {
            return m_historyIncomplete;
        }

        /**
         * @brief A boundary above the OLDEST loaded message ("Load earlier messages"). Only shown while setHistoryIncomplete(true).
         *
         * The owner enables it when the held part of the history is exhausted at the top, so it is not shown over a window that older
         * held rows are still being prepended to. `text` is what the boundary says, `clickable` makes it a button (boundaryClicked(false)).
         */
        void setTopBoundary(bool enable, const QString& text={}, bool clickable=false);

        /**
         * @brief A boundary above the message `id`, the lowest message held above a gap in the middle of the history. Only shown while
         * setHistoryIncomplete(true). boundaryClicked(true) is emitted by its click.
         */
        void setGapBoundary(const Id& id, const QString& text, bool clickable);

        void clearGapBoundary();

        /**
         * @brief The history floor: the messages at or below the sort value `floor` are history from before this device, never loaded.
         * A line with `text` is drawn above the first row above the floor (uise/desktop/historyfloor.hpp for the rule), only while the
         * history is complete (setHistoryIncomplete(false)) and, when that row is the oldest loaded one, only once the start of the chat
         * is loaded. The view recomputes it on every pass over the list, so a floor that moves moves the line.
         */
        void setHistoryFloor(const SortValue& floor, const QString& text);

        void clearHistoryFloor();

        //! Whether the view holds no row at all.
        bool isEmptyList() const;

        //! Sort value of the oldest loaded item, null for an empty list.
        SortValue firstSortValue() const;

        bool eachMessage(MessageHandler handler);

        bool rEachMessage(MessageHandler handler);

        void readjustList();

        ChatDateSubtitle* dateSubtitle() const
        {
            return m_dateSubtitle;
        }

        void setDateSubtitleEnabled(bool enable)
        {
            m_dateSubtitleEnabled=enable;
            if (!enable)
            {
                m_dateSubtitle->hideNow();
            }
        }

        bool isDateSubtitleEnabled() const noexcept
        {
            return m_dateSubtitleEnabled;
        }

        ChatFloatingAvatar* floatingAvatar() const
        {
            return m_floatingAvatar;
        }

        void setFloatingAvatarEnabled(bool enable)
        {
            m_floatingAvatarEnabled=enable;
            if (!enable)
            {
                m_floatingAvatar->hideNow();
                setObscuredAvatarMessage(nullptr);
            }
            else
            {
                scheduleFloatingAvatarUpdate();
            }
        }

        bool isFloatingAvatarEnabled() const noexcept
        {
            return m_floatingAvatarEnabled;
        }

        /**
         * @brief Receiver of the geometry audit's reports -- see scheduleGeometryAudit().
         *
         * Invoked, at most a handful of times per minute, when the delayed audit found a message
         * row whose own geometry was inconsistent (a widget shorter than its size hint, i.e.
         * something visibly clipped) and repaired it. The argument is
         * AbstractChatMessage::checkGeometry()'s description (which check failed plus the measured
         * numbers). Never invoked while everything is healthy, so it is safe to leave on in soak
         * builds. Defaults to one qWarning() line.
         */
        void setGeometryRepairCb(std::function<void (const QString&)> cb)
        {
            m_geometryRepairCb=std::move(cb);
        }

    protected:

        void mouseMoveEvent(QMouseEvent *event) override;
        void mouseReleaseEvent(QMouseEvent* event) override;

        //! App-wide filter: this widget's own top-level window losing activation is what marks
        //! m_dragTrustSuspect (see its own doc comment); any QEvent::MouseButtonPress anywhere
        //! in the app is what clears it again.
        bool eventFilter(QObject* watched, QEvent* event) override;

        void resizeEvent(QResizeEvent* event) override;
        void keyPressEvent(QKeyEvent* event) override;

        //! Re-derives the floating avatar after this view was hidden and shown again (e.g. a chat
        //! page switched away from and back). updateFloatingAvatar() bails out while the window
        //! is unmapped -- its mapToGlobal() reads would be meaningless -- so any list change that
        //! happened meanwhile left both the floating copy's position and whichever row is
        //! setAvatarObscured() stale, and nothing else is guaranteed to fire once shown again.
        void showEvent(QShowEvent* event) override;

    private:

        QBoxLayout* m_layout=nullptr;
        ChatMessagesViewWidget<BaseMessageT,Traits>* m_listView=nullptr;
        bool m_selectionMode=false;

        ChatDateSubtitle* m_dateSubtitle=nullptr;
        bool m_dateSubtitleEnabled=true;

        ChatFloatingAvatar* m_floatingAvatar=nullptr;
        bool m_floatingAvatarEnabled=true;
        SingleShotTimer* m_floatingAvatarTimer=nullptr;

        //! Set for ChatFloatingAvatar::modeChangeBlockMs() after the avatars-on/avatars-off
        //! switch -- see blockFloatingAvatar().
        bool m_floatingAvatarBlocked=false;
        SingleShotTimer* m_floatingAvatarBlockTimer=nullptr;

        //! Delayed geometry audit, see scheduleGeometryAudit().
        SingleShotTimer* m_geometryAuditTimer=nullptr;
        std::function<void (const QString&)> m_geometryRepairCb;
        //! True while auditGeometry() runs: its own repairs re-negotiate bubbles synchronously and
        //! must not re-schedule the audit that is already running.
        bool m_inGeometryAudit=false;
        //! Consecutive audits that still found something to repair -- bounds the audit/repair
        //! cycle when a problem is not fixable by repairGeometry() (reset by a clean audit).
        int m_geometryAuditStreak=0;
        //! Times of the most recent reports, for the rate limit in auditGeometry().
        std::deque<std::chrono::steady_clock::time_point> m_geometryReportTimes;
        //! The finding last reported for a row (checkGeometry()'s description), keyed by the row's
        //! address, so a finding that repairGeometry() did not fix is not repaired and reported
        //! again on every later audit. An entry is dropped when its row passes a check; the map is
        //! cleared if it ever grows large (rows are destroyed by the flyweight list, so keys can go
        //! stale -- harmless, a reused address only has to differ in its description to be reported).
        std::unordered_map<const QWidget*,QString> m_geometryReported;

        //! The message whose own anchored avatar is currently force-hidden because the floating
        //! copy is sitting over it (AbstractChatMessage::setAvatarObscured()). QPointer because
        //! the flyweight list destroys scrolled-away rows: a dropped row reads back null and the
        //! next updateFloatingAvatar() pass simply re-derives from scratch.
        QPointer<AbstractChatMessage> m_obscuredAvatarMsg;

        FuncItemsRequested m_onItemsRequested;
        MessageBuilder m_messageBuilder;

        //! See setHistoryIncomplete() and the boundaries.
        struct BoundaryLook
        {
            bool enabled=false;
            QString text;
            bool clickable=false;
        };
        bool m_historyIncomplete=false;
        BoundaryLook m_topBoundary;
        BoundaryLook m_gapBoundary;
        std::optional<Id> m_gapBoundaryId;

        //! See setHistoryFloor().
        std::optional<SortValue> m_historyFloor;
        QString m_historyFloorText;

        //! The last answer of emptyChanged()
        bool m_wasEmpty=true;
        void updateEmptyState(bool empty);

        QPointer<AbstractChatMessage> m_chatUnderMouse;

        //! Message under the left-button press that started the current drag gesture, until
        //! mouseMoveEvent() has processed the gesture's first message (see there). Lets a drag
        //! that starts inside a bubble's text, and only reaches this view once the pointer is
        //! already over another bubble, still select its origin.
        QPointer<AbstractChatMessage> m_pressedMessage;

        QPointer<AbstractChatMessage> m_highlightedMessage;
        QPoint m_lastMousePos;
        std::map<Id,Data> m_selectedMessages;
        std::optional<bool> m_mouseMoveUp;

        //! Set on this widget's own window losing activation (eventFilter()'s WindowDeactivate
        //! catch), cleared on the next genuine QEvent::MouseButtonPress anywhere in the app.
        //! While true, mouseMoveEvent() ignores what QMouseEvent::buttons() reports rather than
        //! acting on it -- confirmed by log capture that after a fullscreen top-level window
        //! (the image viewer) steals activation without a normal click-release cycle completing,
        //! buttons() keeps reporting LeftButton down on every subsequent plain mouse move,
        //! seemingly indefinitely, even though no button is physically held. This is consistent
        //! with a *native* (AppKit) drag-tracking session on macOS that never received its
        //! matching mouseUp (swallowed during the fullscreen/Space transition animation) and so
        //! keeps delivering "dragged" rather than "moved" native events until a genuinely fresh
        //! press/release pair resyncs it -- state this class cannot correct directly, only work
        //! around by not trusting buttons() until it sees independent evidence (a real press)
        //! that the OS's own tracking is sane again.
        bool m_dragTrustSuspect=false;

        int m_messageBubbleOuterWidth=0;
        int m_messageMinWidth=0;
        int m_messageMaxWidth=QWIDGETSIZE_MAX;

        //! messageContentWidth() the last all-messages adjustMessagesSizes() pass ran with. The
        //! two resize-driven passes (resizeEvent() and its 50ms follow-up) skip themselves while
        //! it still matches: a bubble pass depends on nothing but that width, and a height-only
        //! resize (e.g. the composer's formatting-mode toggle) otherwise re-negotiated every
        //! bubble and re-rendered every image preview on screen for nothing. -1 until the first
        //! pass. Explicit callers (alignment/avatar setting changes) always run regardless.
        int m_lastAdjustedContentWidth=-1;

        SingleShotTimer* m_resizeTimer=nullptr;
        SingleShotTimer* m_selectionModeTimer=nullptr;

    private:

        //! Clears the per-move drag-tracking state mouseMoveEvent() reads
        //! (m_chatUnderMouse/m_lastMousePos/m_mouseMoveUp/m_pressedMessage). Called from
        //! mouseReleaseEvent() for a normal click-release, from eventFilter() on a left press
        //! inside this view (a press in a bubble's text browser has its release accepted by the
        //! browser, so mouseReleaseEvent() may never run), and from eventFilter()'s
        //! WindowDeactivate catch so a stale
        //! m_chatUnderMouse does not linger across the gap m_dragTrustSuspect actually closes
        //! (see that member's own doc comment) -- this alone does not stop mouseMoveEvent() from
        //! reacting to the *next* move, only tidies state left over from the move just before
        //! the window lost activation.
        void resetMouseSelectionState();

        Message* makeMessage(const Data& data);

        void onJumpRequested(Direction direction, bool forceLongJump, Qt::KeyboardModifiers modifiers);

        //! Below this the viewport has not been laid out yet (e.g. a page loaded before it was ever
        //! shown), so "what covers it" is meaningless and fillViewportOnly loads everything.
        constexpr static int MinFillViewportHeight=100;

        //! How tall the built bubbles must be for a fillViewportOnly load: the viewport plus half a
        //! screen, absorbing the separators/headers adjustMessageList() adds after measuring. 0
        //! when the viewport has no usable size yet (load everything).
        int fillViewportHeight() const;

        //! `fillHeight` > 0 (forLoad or jumpToEnd only): build newest first and stop once the
        //! built bubbles are that tall -- see loadMessages()' fillViewportOnly. Returns how many of
        //! the newest items were built.
        size_t insertFetched(bool forLoad, const std::vector<Data>& items, int wasRequestedMaxCount=0, Direction wasRequestedDirection=Direction::END, bool jumpToEnd=false, int fillHeight=0);

        void replaceSelectedData(Message* msg);

        void doInsertMessage(const Data& item);
        void doRemoveMessage(const Id& id);
        void doReorderMessage(const Id& id);
        void adjustCurrentMessagesList();

        void onMessageClicked(const Id& id);

        void adjustMessagesSizes(std::vector<Message*>* messages=nullptr);

        //! The list only needs a horizontal scrollbar when the viewport is narrower than the
        //! minimum bubble width: every wider viewport has its bubbles renegotiated to fit. With
        //! ScrollBarAsNeeded the list is sized from the rows' size hints, which right after a
        //! viewport resize still belong to the previous width (the layout resizes the viewport
        //! before resizeEvent() renegotiates) -- a stale hint wider than the new viewport made the
        //! list overflow for a moment, showing the (auto-hidden but 8px tall) bar and shifting the
        //! bottom-stuck content up and back. ScrollBarAlwaysOff sizes the list to the viewport.
        void updateHorizontalScrollBarPolicy();

        int messageContentWidth() const;
        int defaultMessageContentWidth() const;
        void adjustMesssageSize(Message* msg);

        //! Pushes effectiveAlignSent() onto every message already loaded. Connected (ctor) to
        //! effectiveAlignSentChanged(), which fires from either a setAlignSentMode() call or an
        //! Auto-mode resizeEvent() crossing alignSentLeftWidth() -- see
        //! AbstractChatMessagesView::updateEffectiveAlignSent().
        void applyAlignSentToMessages();

        //! Pushes senderAvatarsAlways() onto every message already loaded. Connected (ctor) to
        //! senderAvatarsAlwaysChanged(). Same shape and same m_messageBubbleOuterWidth-refresh
        //! concern as applyAlignSentToMessages() -- entering/leaving group-chat mode changes the
        //! forced avatar column width exactly as an alignment flip does.
        void applySenderAvatarsAlwaysToMessages();

        void onUserScrolled();
        void updateDateSubtitleText();
        void updateDateSubtitleOcclusion();

        //! Coalesce a floating-avatar recompute onto the next event-loop turn. Every trigger goes
        //! through this: a single scroll gesture can produce a userScrolledCb, a
        //! viewportChangedCb and a QEvent::Move on the list's inner widget, all describing the
        //! same frame -- see updateFloatingAvatar()'s own doc comment for why viewportChangedCb
        //! alone is not enough to drive this.
        void scheduleFloatingAvatarUpdate();
        void updateFloatingAvatar();

        /**
         * @brief Re-check the geometry of every visible message row after things have settled.
         *
         * A message bubble is not sized by a layout, so a change of its content's height that
         * nobody re-measured (a file row swapped for another kind, an info line toggled, a caption
         * re-wrapped, a page shown after updates arrived while it was hidden, ...) leaves the
         * bubble clipped at the bottom, and nothing repairs it later. This is the safety net behind
         * the targeted fixes: coalesced onto a quiet moment 300 ms after the last trigger (scroll,
         * viewport change, a message inserted/updated, a bubble re-negotiated, the view shown), it
         * asks each visible row for AbstractChatMessage::checkGeometry() and repairs the ones that
         * fail with repairGeometry(), reporting each through setGeometryRepairCb().
         */
        void scheduleGeometryAudit();
        void auditGeometry();

        //! Park the floating copy and hand every row its own avatar back, then suppress the
        //! whole mechanism for ChatFloatingAvatar::modeChangeBlockMs(). Called when
        //! effectiveAlignSent() flips, i.e. the chat switched between showing and hiding
        //! per-message avatars: that relayouts every row, so both the position the copy would be
        //! placed at and the row it would be covering are in flux until it settles.
        void blockFloatingAvatar();

        //! Force-hide `msg`'s own anchored avatar because the floating copy now covers it,
        //! releasing whichever message was previously held that way. Pass nullptr to release
        //! without obscuring anything. See AbstractChatMessage::setAvatarObscured().
        void setObscuredAvatarMessage(AbstractChatMessage* msg);
};

}

#endif // UISE_DESKTOP_CHATMESSAGESVIEW_HPP
