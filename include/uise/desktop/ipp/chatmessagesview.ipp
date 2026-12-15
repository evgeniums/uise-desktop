/**
@copyright Evgeny Sidorov 2022

This software is dual-licensed. Choose the appropriate license for your project.

1. The GNU GENERAL PUBLIC LICENSE, Version 3.0
     (see accompanying file [LICENSE-GPLv3.md](LICENSE-GPLv3.md) or copy at https://www.gnu.org/licenses/gpl-3.0.txt)
    
2. The GNU LESSER GENERAL PUBLIC LICENSE, Version 3.0
     (see accompanying file [LICENSE-LGPLv3.md](LICENSE-LGPLv3.md) or copy at https://www.gnu.org/licenses/lgpl-3.0.txt).

You may select, at your option, one of the above-listed licenses.

*/

/****************************************************************************/

/** @file uise/desktop/ipp/chatmessagesview.ipp
*
*  Defines ChatMessagesView.
*
*/

/****************************************************************************/

#ifndef UISE_DESKTOP_CHATMESSAGESVIEW_IPP
#define UISE_DESKTOP_CHATMESSAGESVIEW_IPP

#include <algorithm>
#include <vector>

#include <QDebug>

#include <QClipboard>
#include <QApplication>
#include <QCursor>

#include <uise/desktop/utils/layout.hpp>
#include <uise/desktop/utils/directchildwidget.hpp>
#include <uise/desktop/style.hpp>

#include <uise/desktop/chatmessage.hpp>
#include <uise/desktop/chatmessagesview.hpp>
#include <uise/desktop/chatsectiondates.hpp>
#include <uise/desktop/ipp/flyweightlistview.ipp>

// Written as the literal namespace, not the UISE_DESKTOP_NAMESPACE_BEGIN macro: lupdate cannot expand a macro-opened
// namespace, so it records tr() calls in this file under an unqualified context that does not
// match what moc (a real preprocessor) resolves at runtime -- translations for every string here
// would silently stay in English. Do not revert to the macro form. See task-localization-framework.md.
namespace uise {

/************************* HTreeFlyweightListItem ******************************/

//--------------------------------------------------------------------------

template <typename BaseMessageT, typename Traits>
void ChatMessagesViewItem<BaseMessageT,Traits>::setDateSeparatorVisible(bool enable, bool withYear)
{
    m_dtSepVisible=enable;

    AbstractChatSeparatorSection* dateSection=nullptr;
    auto sep=m_ui->topSeparator();
    if (sep==nullptr)
    {
        if (!enable)
        {
            return;
        }

        sep=m_msg->template makeWidget<AbstractChatSeparator,ChatSeparator>(m_ui);
        m_ui->setTopSeparator(sep);
    }

    dateSection=sep->section(AbstractChatSeparatorSection::TypeDate);
    if (dateSection==nullptr)
    {
        if (!enable)
        {
            return;
        }

        dateSection=m_msg->template makeWidget<AbstractChatSeparatorSection,ChatSeparatorSection>(m_ui);
        dateSection->setType(AbstractChatSeparatorSection::TypeDate);
        sep->insertSection(dateSection,0);

        // Clickable only as an affordance for the jump-to-date popup; the connection's context
        // is m_ui (the message widget that owns the section), so Qt drops it when either the
        // section widget or the owning message widget goes away -- the flyweight list may
        // destroy and rebuild both independently of this item.
        dateSection->setClickable(true);
        QObject::connect(
            dateSection,
            &AbstractChatSeparatorSection::clicked,
            m_ui,
            [this,dateSection]()
            {
                if (!m_dateSectionClickedCb)
                {
                    return;
                }
                auto* pill=dateSection->clickableWidget();
                if (pill==nullptr)
                {
                    return;
                }
                m_dateSectionClickedCb(sectionDate(),
                                       pill->mapToGlobal(QPoint{0,pill->height()}));
            }
        );
    }

    // adjustMessageList() re-applies this to every loaded row on every pass; skip the widget
    // writes (setText relayouts the pill) when nothing changed. isHidden() is the explicit
    // show/hide state, so a section that was never shown (fresh, or hidden) still gets applied.
    const auto label=chatDateLabel(QDateTime{sectionDate(),QTime{0,0}},withYear);
    if (!dateSection->isHidden()==enable && dateSection->text()==label)
    {
        return;
    }

    dateSection->setVisible(enable);
    dateSection->setText(label);
}

//--------------------------------------------------------------------------

template <typename BaseMessageT, typename Traits>
void ChatMessagesViewItem<BaseMessageT,Traits>::setUnreadSeparatorVisible(bool enable, const QString& text)
{
    m_unreadSepVisible=enable;

    AbstractChatSeparatorSection* section=nullptr;
    auto sep=m_ui->topSeparator();
    if (sep==nullptr)
    {
        if (!enable)
        {
            return;
        }

        sep=m_msg->template makeWidget<AbstractChatSeparator,ChatSeparator>(m_ui);
        m_ui->setTopSeparator(sep);
    }

    section=sep->section(AbstractChatSeparatorSection::TypeUnreadMessages);
    if (section==nullptr)
    {
        if (!enable)
        {
            return;
        }

        section=m_msg->template makeWidget<AbstractChatSeparatorSection,ChatSeparatorSection>(m_ui);
        section->setType(AbstractChatSeparatorSection::TypeUnreadMessages);
        // after the date, before an informational line, which always stays directly above the
        // (hidden) content it stands for
        sep->insertSection(section,sep->sectionIndex(AbstractChatSeparatorSection::TypeInfo));
    }

    section->setVisible(enable);
    section->setText(text);
}

//--------------------------------------------------------------------------

template <typename BaseMessageT, typename Traits>
void ChatMessagesViewItem<BaseMessageT,Traits>::setBoundaryVisible(bool enable, const QString& text, bool clickable)
{
    m_boundarySepVisible=enable;

    AbstractChatSeparatorSection* section=nullptr;
    auto sep=m_ui->topSeparator();
    if (sep==nullptr)
    {
        if (!enable)
        {
            return;
        }

        sep=m_msg->template makeWidget<AbstractChatSeparator,ChatSeparator>(m_ui);
        m_ui->setTopSeparator(sep);
    }

    section=sep->section(AbstractChatSeparatorSection::TypeBoundary);
    if (section==nullptr)
    {
        if (!enable)
        {
            return;
        }

        section=m_msg->template makeWidget<AbstractChatSeparatorSection,ChatSeparatorSection>(m_ui);
        section->setType(AbstractChatSeparatorSection::TypeBoundary);
        // the first section: the edge of what is held comes before the date of the message above which it stands
        sep->insertSection(section,0);

        // Same wiring as the date section's click: the context is m_ui, so Qt drops it with the message widget.
        QObject::connect(
            section,
            &AbstractChatSeparatorSection::clicked,
            m_ui,
            [this]()
            {
                if (m_boundaryClickedCb)
                {
                    m_boundaryClickedCb();
                }
            }
        );
    }

    // re-applied on every pass over the list: skip the widget writes when nothing changed
    if (!section->isHidden()==enable && section->text()==text && section->isClickable()==clickable)
    {
        return;
    }

    section->setClickable(clickable);
    section->setVisible(enable);
    section->setText(text);
}

//--------------------------------------------------------------------------

template <typename BaseMessageT, typename Traits>
void ChatMessagesViewItem<BaseMessageT,Traits>::setFloorVisible(bool enable, const QString& text)
{
    m_floorSepVisible=enable;

    AbstractChatSeparatorSection* section=nullptr;
    auto sep=m_ui->topSeparator();
    if (sep==nullptr)
    {
        if (!enable)
        {
            return;
        }

        sep=m_msg->template makeWidget<AbstractChatSeparator,ChatSeparator>(m_ui);
        m_ui->setTopSeparator(sep);
    }

    section=sep->section(AbstractChatSeparatorSection::TypeFloor);
    if (section==nullptr)
    {
        if (!enable)
        {
            return;
        }

        section=m_msg->template makeWidget<AbstractChatSeparatorSection,ChatSeparatorSection>(m_ui);
        section->setType(AbstractChatSeparatorSection::TypeFloor);
        // the first section, like the boundary: the edge of the history comes before the date of the message above which it stands.
        // The two are never visible together (the floor only shows while the history is complete).
        sep->insertSection(section,0);
    }

    // re-applied on every pass over the list: skip the widget writes when nothing changed
    if (!section->isHidden()==enable && section->text()==text)
    {
        return;
    }

    section->setClickable(false);
    section->setVisible(enable);
    section->setText(text);
}

//--------------------------------------------------------------------------

template <typename BaseMessageT, typename Traits>
Widget* ChatMessagesViewItem<BaseMessageT,Traits>::doCreateActualWidget(QWidget* parent)
{
    m_ui=m_msg->template makeWidget<AbstractChatMessage,ChatMessage>(parent);
    return m_ui;
}

/************************* ChatMessagesView ******************************/

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
ChatMessagesView<BaseMessageT,Traits>::ChatMessagesView(QWidget* parent)
    : AbstractChatMessagesView(parent)
{
    setObjectName("uiseChatMessagesView");

    // See eventFilter()'s own doc comment: catches this widget's own top-level window losing
    // activation while mouseMoveEvent()'s drag-tracking state was left stuck "pressed".
    qApp->installEventFilter(this);

    m_resizeTimer=new SingleShotTimer(this);
    m_selectionModeTimer=new SingleShotTimer(this);

    m_layout=Layout::vertical(this);

    m_listView=new ChatMessagesViewWidget<BaseMessageT,Traits>(this);
    m_layout->addWidget(m_listView,1);

    m_listView->setItemsAlignment(FlyweightListViewAlignment::Begin);
    m_listView->setPrefetchItemWindowHint(20);
    m_listView->setPrefetchScreensCount(3.0);
    m_listView->setPrefetchItemCount(20);
    m_listView->setFlyweightEnabled(true);
    m_listView->setStickMode(Direction::END);
    // a message appended while the view is at the end scrolls in instead of snapping
    m_listView->setSmoothFollowEnabled(true);
    m_listView->setVerticalScrollBarPlaceHolder(true);

    m_dateSubtitle=new ChatDateSubtitle(m_listView->viewportFrame());

    connect(
        m_dateSubtitle,
        &ChatDateSubtitle::clicked,
        this,
        [this]()
        {
            auto* section=m_dateSubtitle->section();
            if (section==nullptr)
            {
                return;
            }
            auto* pill=section->clickableWidget();
            if (pill==nullptr)
            {
                return;
            }
            emit dateSectionClicked(m_dateSubtitle->dateTime().date(),
                                    pill->mapToGlobal(QPoint{0,pill->height()}));
        }
    );

    m_floatingAvatarTimer=new SingleShotTimer(this);
    m_floatingAvatarBlockTimer=new SingleShotTimer(this);
    m_geometryAuditTimer=new SingleShotTimer(this);

    m_floatingAvatar=new ChatFloatingAvatar(m_listView->viewportFrame());

    connect(
        m_floatingAvatar,
        &ChatFloatingAvatar::clicked,
        this,
        [this]()
        {
            // Requirement: clicking the floating copy must be indistinguishable from clicking the
            // anchored avatar it stands in for, so it has to arrive on the represented message's
            // own signal -- an embedder's existing per-message connection then applies unchanged,
            // sourceWidget included. Emitting another object's signal is the established idiom in
            // this tree (see e.g. editablelabel.hpp's valueWidget->valueEdited()).
            auto* msg=m_floatingAvatar->message();
            if (msg!=nullptr)
            {
                emit msg->avatarClicked();
            }
        }
    );

    // viewportChangedCb (wired below) only fires when the first/last VIEWPORT ITEM changes
    // (FlyweightListView_p::informViewportUpdated()) -- a tall batch scrolling by without either
    // edge item changing produces none, yet the floating avatar's clamp and hide test are
    // per-pixel quantities. Every scroll of any origin, including the programmatic scrollTo()
    // paths that bypass userScrolledCb, moves this inner list widget, so watch it directly too.
    m_listView->itemsParentWidget()->installEventFilter(this);

    m_listView->setUserScrolledCb(
        [this]()
        {
            onUserScrolled();
        }
    );

    m_listView->setInsertItemCb(
        [this](auto itemW)
        {
            auto chatMsg=itemW->item()->ui();

            connect(
                chatMsg,
                &AbstractChatMessage::clicked,
                this,
                [this,id=itemW->id()]()
                {
                    onMessageClicked(id);
                }
            );

            connect(
                chatMsg,
                &AbstractChatMessage::selectionModeRequested,
                this,
                [this]()
                {
                    setSelectionMode(true);
                }
            );

            connect(
                chatMsg,
                &AbstractChatMessage::selectionUpdated,
                this,
                [this,item=itemW->item()](bool selected)
                {
                    if (selected)
                    {
                        m_selectedMessages.emplace(item->id(),item->data());
                    }
                    else
                    {
                        m_selectedMessages.erase(item->id());
                    }
                    emit selectedCountChanged(m_selectedMessages.size());

                    bool noneSelected=m_listView->eachItem(
                        [](const auto* item)
                        {
                            return !item->item()->ui()->isSelected();
                        }
                    );

                    if (noneSelected)
                    {
                        QTimer::singleShot(
                            300,
                            this,
                            [this]()
                            {
                                bool noneSelected=m_listView->eachItem(
                                    [](const auto* item)
                                    {
                                        return !item->item()->ui()->isSelected();
                                    }
                                );
                                if (noneSelected)
                                {
                                    setSelectionMode(false);
                                }
                            }
                        );
                    }
                }
            );
        }
    );

    m_listView->setRequestItemsCb(
        [this](const auto* startItem, size_t maxCount, Direction direction)
        {
            m_onItemsRequested(startItem->sortValue(),maxCount,direction);
        }
    );

    m_listView->setRequestHomeCb(
        [this](bool forceLongJump, Qt::KeyboardModifiers modifiers)
        {
            onJumpRequested(Direction::HOME,forceLongJump,modifiers);
        }
        );

    m_listView->setRequestEndCb(
        [this](bool forceLongJump, Qt::KeyboardModifiers modifiers)
        {
            onJumpRequested(Direction::END,forceLongJump,modifiers);
        }
    );

    m_listView->setViewportChangedCb(
        [this](const auto* startItem, const auto* endItem)
        {
            if (isSelectionMode() && QGuiApplication::mouseButtons() & Qt::LeftButton)
            {
                auto globalCursorPos = QCursor::pos();
                QPoint localCursorPos = this->mapFromGlobal(globalCursorPos);
                auto widgetTopLeft = mapToGlobal(QPoint(0, 0));

                if (globalCursorPos.y() < widgetTopLeft.y() && startItem)
                {
                    if (m_chatUnderMouse)
                    {
                        startItem->widget()->setSelected(m_chatUnderMouse->isSelected());
                    }
                    else
                    {
                        startItem->widget()->setSelected(true);
                    }
                    m_chatUnderMouse=startItem->widget();
                }
                else if (localCursorPos.y() > height() && endItem)
                {
                    if (m_chatUnderMouse)
                    {
                        endItem->widget()->setSelected(m_chatUnderMouse->isSelected());
                    }
                    else
                    {
                        endItem->widget()->setSelected(true);
                    }
                    m_chatUnderMouse=endItem->widget();
                }
            }

            if (m_dateSubtitleEnabled)
            {
                updateDateSubtitleText();
                updateDateSubtitleOcclusion();
            }

            scheduleFloatingAvatarUpdate();

            emit viewportUpdated();
        }
    );

    connect(
        this,
        &AbstractChatMessagesView::effectiveAlignSentChanged,
        this,
        [this]()
        {
            applyAlignSentToMessages();

            // Must run AFTER applyAlignSentToMessages(): that is what re-derives every row's
            // avatar visibility and column width for the new alignment, both of which the
            // floating copy is positioned and matched against.
            blockFloatingAvatar();
        }
    );

    // A live settings change (e.g. the app's "start a new group after N minutes" preference) must
    // re-flow batch boundaries for messages already on screen -- readjustList() re-derives them via
    // the same adjustMessageList() pass every load/insert/update already goes through.
    connect(
        this,
        &AbstractChatMessagesView::batchGapMinutesChanged,
        this,
        [this]()
        {
            readjustList();
        }
    );

    // Same shape as the effectiveAlignSentChanged connection above: entering/leaving group-chat
    // mode changes every row's forced avatar geometry (ChatMessage::updateAvatarForced()), so the
    // floating copy must be re-blocked AFTER applySenderAvatarsAlwaysToMessages() has re-derived it,
    // for the same reason.
    connect(
        this,
        &AbstractChatMessagesView::senderAvatarsAlwaysChanged,
        this,
        [this]()
        {
            applySenderAvatarsAlwaysToMessages();
            blockFloatingAvatar();
        }
    );
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
ChatMessagesView<BaseMessageT,Traits>::~ChatMessagesView()
{
    qApp->removeEventFilter(this);
    m_listView->itemsParentWidget()->removeEventFilter(this);
    m_listView->resetCallbacks();
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::setSelectionMode(bool enable)
{
    m_selectionModeTimer->shot(
        150,
        [this]()
        {
            emit selectionModeToggled(m_selectionMode);
        },
        true
    );
    if (!enable)
    {
        emit selectionModeToggled(false);
    }

    if (m_selectionMode==enable)
    {
        return;
    }

    m_selectionMode=enable;
    m_listView->eachItem(
        [enable](const auto* item)
        {
            item->item()->ui()->setSelectionMode(enable);
            return true;
        }
    );
    if (!m_selectionMode)
    {
        m_chatUnderMouse=nullptr;
        m_pressedMessage=nullptr;
        m_lastMousePos=QPoint{};
        m_selectedMessages.clear();
        m_mouseMoveUp.reset();
    }

    // update messages' widths
    auto msg=m_listView->firstViewportItem();
    if (msg==nullptr)
    {
        msg=m_listView->lastViewportItem();
    }
    if (msg!=nullptr)
    {
        m_messageBubbleOuterWidth=msg->widget()->bubbleOuterWidth();
    }
    adjustMessagesSizes();

    emit selectedCountChanged(m_selectedMessages.size());
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::clearOtherContentsSelection(const Id& id)
{
    m_listView->eachItem(
        [&id](const auto* item)
        {
            if (item->id()!=id)
            {
                item->item()->ui()->clearContentSelection();
            }
            return true;
        }
    );
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::onMessageClicked(const Id& id)
{
    if (!isSelectionMode())
    {
        clearOtherContentsSelection(id);
    }
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::onJumpRequested(Direction direction, bool forceLongJump, Qt::KeyboardModifiers modifiers)
{
    if (forceLongJump || (modifiers & Qt::ControlModifier))
    {
        if (direction==Direction::HOME)
        {
            emit reloadRequested();
        }
        else if (m_onItemsRequested)
        {
            // direction is to home but from the last (nullptr) element
            m_onItemsRequested(Id{},m_listView->prefetchItemWindow(),Direction::HOME);
        }
    }
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::adjustMessageList(std::vector<Message*>& messages, std::optional<bool> startReachedArg)
{
    // Non-empty on entry means this pass is merging in a just-loaded/fetched batch
    // (insertFetched(), loadMessagesAround()); empty means a pure re-adjust of what is already
    // loaded (adjustCurrentMessagesList() <- insertMessage()/readjustList()/update paths). See
    // wasStuckToEnd below for why this distinction matters.
    const bool mergingFetchedBatch=!messages.empty();

    m_listView->eachItem(
        [&messages](const ChatMessageViewItemWrapper<BaseMessageT,Traits>* msgItem)
        {
            messages.emplace_back(msgItem->item());
            return true;
        }
    );
    std::sort(messages.begin(),messages.end(),[](const auto& l, const auto& r) { return *l<*r;});

    // Captured BEFORE the loop below can flip #bottomSpace's visibility on what becomes the
    // final message (ChatMessage::updateLastInBatch(), e.g. an invitation message arriving as
    // the new last-in-batch): that toggle grows the row's true height by chat.qss's 6px
    // #bottomSpace, and ChatMessage::updateLastInBatch()'s own updateGeometry() call now
    // propagates it to LinkedListView synchronously -- but FlyweightListView_p's own at-edge
    // check (compensateSizeChange()) reads its m_atEnd snapshot from BEFORE this same pass, so a
    // row growing while already flush at the end can still leave the view scrolled exactly
    // bottomSpace's height past the true end (last bubble flush against the viewport, no gap
    // above the composer). This snapshot is what lets the single-shot below tell "was already
    // stuck to the end" apart from "the user is scrolled up and must stay there".
    //
    // Gated on !mergingFetchedBatch and a non-empty list: a pass that is itself merging in a
    // fetched batch is never "was already stuck to the end" in the sense this guard means --
    // loadMessagesAround() (jump to a message) calls this right after m_listView->clear(), where
    // isScrollAtEdge(END) is trivially true on the empty list, and insertFetched()'s append
    // branch is exactly the prefetch traffic that must be free to land below the viewport
    // without being yanked back down. Without this gate the two combine into a runaway loop: a
    // jump into old history snapshots wasStuckToEnd=true on the empty list, scrollToItem() lands
    // on the target, then the deferred re-assert below scrolls to the end of the just-loaded
    // window, which triggers a Direction::END prefetch, which re-enters this function already
    // genuinely at the end, which re-asserts again -- repeating until the chat's true last
    // message is reached. The #bottomSpace case this guard was written for always arrives via
    // insertMessage()/readjustList(), which pass an empty vector, so it still re-asserts.
    bool wasStuckToEnd=!mergingFetchedBatch && m_listView->itemCount()>0
                     && m_listView->stickMode()==Direction::END && m_listView->isFollowingStickEdge();

    // Whether the oldest item of the merged list is known to be the very first message of the
    // chat. Only then does it get a date separator and count as first-in-batch (sender header):
    // while older messages may still be prefetched, they could turn out to share its date/sender,
    // and decorating it early makes the separator/header flash and vanish right after the first
    // fetch. Deferring is invisible instead -- if the prefetch proves them needed they appear
    // ABOVE the content already on screen. Load paths pass the answer explicitly because their
    // list markers are not set yet while this runs (clear()/loadItems() wipe them, they are set
    // right after); every other pass reads it from the list.
    // An incomplete history never has its start reached: the rows older than the oldest loaded one are on their way
    // (setHistoryIncomplete()).
    const bool startReached=!m_historyIncomplete
                            && (startReachedArg.has_value() ? *startReachedArg : m_listView->isBeginLoaded());

    // the row the history floor line stands above, if any (only while the history is complete)
    const int floorIndex=m_historyIncomplete
        ? -1
        : historyFloorIndex(
            messages.size(),
            [&messages](size_t index)
            {
                return messages[index]->msg()->sortValue();
            },
            m_historyFloor.has_value() ? *m_historyFloor : SortValue{},
            m_historyFloor.has_value(),
            startReached
        );

    // The date sections of the rows: the dates never go back, see chatSectionDates()
    const auto sections=chatSectionDates(
        messages.size(),
        [&messages](size_t index)
        {
            return messages[index]->msg()->dateTime().date();
        },
        startReached,
        QDate::currentDate()
    );

    bool hasUnreadSep=false;
    bool prevLastInBatch=startReached;
    for (size_t i=0;i<messages.size();i++)
    {
        auto msg=messages[i];

        // add date separator
        const auto& section=sections[i];
        msg->setSectionDate(section.date);
        msg->setDateSeparatorVisible(section.separator,section.withYear);

        // update unread separator
        if (!hasUnreadSep && msg->isUnread() && i<(messages.size()-1))
        {
            msg->setUnreadSeparatorVisible(true,unreadSeparatorTitle());
            hasUnreadSep=true;
        }
        else if (msg->isUnreadSeparatorVisible())
        {
            msg->setUnreadSeparatorVisible(false);
        }

        // the edge of the history the device holds: above the oldest row (when the owner says the held part is exhausted
        // there) and above the lowest row held over a gap in the middle
        {
            const BoundaryLook* look=nullptr;
            bool gap=false;
            if (m_historyIncomplete)
            {
                if (i==0 && m_topBoundary.enabled)
                {
                    look=&m_topBoundary;
                }
                else if (m_gapBoundaryId.has_value() && m_gapBoundary.enabled && msg->id()==*m_gapBoundaryId)
                {
                    look=&m_gapBoundary;
                    gap=true;
                }
            }
            msg->setBoundaryClickedCb(
                [this,gap]()
                {
                    emit boundaryClicked(gap);
                }
            );
            msg->setBoundaryVisible(look!=nullptr,look!=nullptr ? look->text : QString{},look!=nullptr && look->clickable);
        }

        // the history floor: at most one row of the list carries the line
        {
            const bool floorHere=static_cast<int>(i)==floorIndex;
            msg->setFloorVisible(floorHere,floorHere ? m_historyFloorText : QString{});
        }

        // update last in batch for prev msg
        if (msg->isTopSeparatorVisible() && i>0)
        {
            prevLastInBatch=true;
            messages[i-1]->ui()->setLastInBatch(true);
        }
        else if (i==0 && (msg->isBoundaryVisible() || msg->isFloorVisible()))
        {
            // a boundary or the floor line starts a batch of its own: the oldest row shows its sender below it
            prevLastInBatch=true;
        }

        // set first in batch
        msg->ui()->setFirstInBatch(prevLastInBatch);

        // check if the next message is by same author, close enough in time, or last in list
        auto lastInBatch = i==messages.size()-1;
        if (!lastInBatch)
        {
            auto* next=messages[i+1]->msg();
            lastInBatch=!msg->msg()->sameSender(next) || batchGapExceeded(msg->msg()->dateTime(),next->dateTime());
        }
        msg->ui()->setLastInBatch(lastInBatch);

        // set prevLastInBatch
        prevLastInBatch=lastInBatch;
    }

    updateEmptyState(messages.empty());

    // Batch boundaries (first/last-in-batch) and avatar visibility may all have just shifted --
    // covers load/insert/remove/reorder/update, every one of which funnels through here.
    scheduleFloatingAvatarUpdate();

    // Belt-and-suspenders re-assertion of the end stick, only when this pass found the view
    // already flush at the end on entry, was NOT merging in a fetched batch, and had a
    // non-empty list to begin with (wasStuckToEnd, snapshotted above): a narrowly-scoped
    // guarantee that an in-place geometry change on an already-loaded row -- such as a
    // #bottomSpace toggle landing on the final row, however its geometry propagates -- never
    // leaves the view over-scrolled past the true end. It must never fire for content arriving
    // via a load/fetch/jump, only for a re-adjust of what is already on screen -- see
    // mergingFetchedBatch above for why. Deferred via QTimer::singleShot(0) rather than checked
    // synchronously here: the geometry changes from the loop above (ui()->setLastInBatch()) are
    // not necessarily laid out yet at this point, so isScrollAtEdge() below needs to run on the
    // next event-loop turn, once they have settled -- same reasoning as
    // scheduleFloatingAvatarUpdate()'s own deferral a few lines up. `this` as context is the
    // usual Qt guard against the view being destroyed before the timer fires; m_listView is
    // re-checked for the same reason.
    if (wasStuckToEnd)
    {
        QTimer::singleShot(
            0,
            this,
            [this]()
            {
                if (m_listView!=nullptr && m_listView->stickMode()==Direction::END
                    && !m_listView->isFollowingStickEdge())
                {
                    // followStickEdge(), not scrollToEdge(END): honours the follow limit (an
                    // incoming message in an inactive chat must not push the first unseen one
                    // out of the top of the viewport -- see FlyweightListView::setFollowLimit()).
                    m_listView->followStickEdge();
                }
            }
        );
    }
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
size_t ChatMessagesView<BaseMessageT,Traits>::insertFetched(bool forLoad, const std::vector<Data>& dbItems, int wasRequestedMaxCount, Direction wasRequestedDirection, bool jumpToEnd, int fillHeight)
{
    std::vector<Message*> messages;
    std::vector<ChatMessageViewItemWrapper<BaseMessageT,Traits>> messageItems;

    // Whether every item was built -- false only when fillHeight stopped the build early and the
    // older rest of dbItems is left to the caller (see loadMessages()' fillViewportOnly).
    bool allBuilt=true;
    if ((forLoad || jumpToEnd) && fillHeight>0)
    {
        // Newest first, measuring as we go: each bubble is sized right away so its height is
        // known. adjustMessagesSizes() below sizes it once more after adjustMessageList() has set
        // its batch position (sender header, tail), which can change it slightly -- the half
        // screen loadMessages() adds on top of the viewport absorbs that.
        int filled=0;
        size_t i=dbItems.size();
        while (i>0 && filled<fillHeight)
        {
            --i;
            auto message=makeMessage(dbItems[i]);
            adjustMesssageSize(message);
            filled+=message->ui()->sizeHint().height();

            messages.push_back(message);
            messageItems.push_back(message);
        }
        allBuilt=(i==0);
        std::reverse(messages.begin(),messages.end());
        std::reverse(messageItems.begin(),messageItems.end());
    }
    else
    {
        for (const auto& dbItem : dbItems)
        {
            auto message=makeMessage(dbItem);

            messages.push_back(message);
            messageItems.push_back(message);
        }
    }

    if (forLoad || jumpToEnd)
    {
        // A load shorter than requested starts at the true beginning of the chat -- see
        // adjustMessageList() for why that matters. An unknown request size (0) never claims it,
        // and neither does a partial build: older items of this very load are still to come.
        const bool startReached=allBuilt
                                && !m_historyIncomplete
                                && wasRequestedMaxCount>0
                                && messageItems.size()<static_cast<size_t>(wasRequestedMaxCount);

        m_listView->clear();
        adjustMessageList(messages,startReached);

        adjustMessagesSizes(&messages);
        m_listView->loadItems(messageItems);

        // Must run AFTER loadItems(), not before: loadItems() calls FlyweightListView::clear()
        // internally, which resets m_minSortValueSet/m_maxSortValueSet to false -- setting these
        // markers before loadItems() had them silently wiped the moment it ran, leaving
        // canFetchAfter/canFetchBefore permanently true for this freshly loaded window (see the
        // matching comment in loadMessagesAround() below for the full consequence chain).
        if (startReached && !messageItems.empty())
        {
            m_listView->setMinSortValue(messageItems.front().sortValue());
        }
        else
        {
            m_listView->setMinSortValue({});
        }
        if (messageItems.empty())
        {
            m_listView->setMaxSortValue({});
        }
        else
        {
            m_listView->setMaxSortValue(messageItems.back().sortValue());
        }

        if (!forLoad)
        {
            // special case for jump-to-end
            m_listView->scrollToEdge(Direction::END);
        }
    }
    else
    {
        if (messageItems.empty())
        {
            // adjust min and max sort values
            if (wasRequestedDirection==Direction::END)
            {
                auto last=m_listView->lastItem();
                if (last!=nullptr)
                {
                    m_listView->setMaxSortValue(last->sortValue());
                }
            }
            else
            {
                auto first=m_listView->firstItem();
                if (first!=nullptr && !m_historyIncomplete)
                {
                    m_listView->setMinSortValue(first->sortValue());

                    // The start of history is now known, so the oldest item may finally get its
                    // date separator / sender header (deferred until now, see adjustMessageList()).
                    m_listView->beginUpdate();
                    adjustCurrentMessagesList();
                    m_listView->endUpdate();
                }
            }
        }
        else
        {
            m_listView->beginUpdate();

            // preprocess list with merged existing and new messages
            const bool reachesStart=wasRequestedDirection!=Direction::END
                                    && !m_historyIncomplete
                                    && messageItems.size()<static_cast<size_t>(wasRequestedMaxCount);
            adjustMessageList(messages,reachesStart ? std::optional<bool>(true) : std::nullopt);

            // insert items to the list
            adjustMessagesSizes(&messages);

            m_listView->insertContinuousItems(messageItems,false);

            // A batch shorter than requested means the db had nothing more on that side, so the
            // newly-loaded edge item IS the boundary -- set the marker unconditionally (not
            // widen-only as before) from the list's own post-insert edge. The previous
            // widen-only guard (only raise max / only lower min) could never move a marker past
            // the "unknown end" sentinel (an all-`f` ObjectId, larger than any real value, used
            // by e.g. whitemdesktop's jump-to-date fetch) toward a real value, so a window opened
            // mid-history kept the sentinel forever even once its true tail was loaded here --
            // "jump to end" kept doing a full reload despite the true last message already being
            // on screen. Reading the post-insert list edge (rather than messageItems' own front/
            // back) keeps this correct if a live message arrived meanwhile via doInsertMessage().
            // Must run before endUpdate(), which triggers resizeList()/viewportUpdated() --
            // scroll-driven prefetch reads the marker there.
            //
            // Note: a batch shortened only because the caller's own item-building step silently
            // dropped one malformed item still pins here -- the same pre-existing risk the
            // empty-batch branch above already carries.
            if (messageItems.size()<static_cast<size_t>(wasRequestedMaxCount))
            {
                if (wasRequestedDirection==Direction::END)
                {
                    auto last=m_listView->lastItem();
                    if (last!=nullptr)
                    {
                        m_listView->setMaxSortValue(last->sortValue());
                    }
                }
                else
                {
                    auto first=m_listView->firstItem();
                    if (first!=nullptr && !m_historyIncomplete)
                    {
                        m_listView->setMinSortValue(first->sortValue());
                    }
                }
            }

            m_listView->endUpdate();
        }
    }

    return messageItems.size();
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
int ChatMessagesView<BaseMessageT,Traits>::fillViewportHeight() const
{
    const auto viewportHeight=m_listView->viewportSize().height();
    if (viewportHeight<MinFillViewportHeight)
    {
        return 0;
    }
    return viewportHeight+viewportHeight/2;
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
size_t ChatMessagesView<BaseMessageT,Traits>::loadMessages(const std::vector<Data>& items, int wasRequestedMaxCount, bool fillViewportOnly)
{
    const int fillHeight=fillViewportOnly ? fillViewportHeight() : 0;
    return insertFetched(true,items,wasRequestedMaxCount,Direction::END,false,fillHeight);
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
size_t ChatMessagesView<BaseMessageT,Traits>::insertContinuousMessages(const std::vector<Data>& items, int wasRequestedMaxCount, Direction wasRequestedDirection, bool wasStratItem, bool fillViewportOnly)
{
    const int fillHeight=(fillViewportOnly && wasStratItem) ? fillViewportHeight() : 0;
    return insertFetched(false,items,wasRequestedMaxCount,wasRequestedDirection,wasStratItem,fillHeight);
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
std::pair<size_t,size_t> ChatMessagesView<BaseMessageT,Traits>::loadMessagesAround(const std::vector<Data>& items, const Id& anchorId,
                                                                                    const SortValue& minSortValue, const SortValue& maxSortValue,
                                                                                    int offset, bool fillViewportOnly)
{
    // Mirrors insertFetched()'s forLoad branch (clear + reload the whole list), but the min/max
    // sort-value markers come from the caller instead of being inferred from an edge load -- a
    // mid-list window can't tell on its own whether there is more data before/after it.
    std::vector<Message*> messages;
    std::vector<ChatMessageViewItemWrapper<BaseMessageT,Traits>> messageItems;

    // [first,last) of `items` actually built.
    size_t first=0;
    size_t last=items.size();

    const int viewportHeight=fillViewportOnly ? m_listView->viewportSize().height() : 0;
    size_t anchorIdx=items.size();
    if (viewportHeight>=MinFillViewportHeight)
    {
        for (size_t i=0;i<items.size();i++)
        {
            if (Traits::id(items[i])==anchorId)
            {
                anchorIdx=i;
                break;
            }
        }
    }

    if (anchorIdx<items.size())
    {
        // Outward from the anchor, measuring as we go -- see insertFetched()'s own fill loop for
        // why each bubble is sized right away.
        auto build=[this,&items](size_t i, int& filled)
        {
            auto message=makeMessage(items[i]);
            adjustMesssageSize(message);
            filled+=message->ui()->sizeHint().height();
            return message;
        };

        // scrollToItem() puts the anchor's top `offset` px below the viewport's top, so the
        // anchor and what follows it fill the screen from there down.
        std::vector<Message*> below;
        int filledBelow=0;
        size_t i=anchorIdx;
        while (i<items.size() && filledBelow<viewportHeight+viewportHeight/2)
        {
            below.push_back(build(i,filledBelow));
            ++i;
        }
        last=i;

        // Above the anchor: its `offset` plus half a screen -- and whatever the newer side could
        // not cover, since scrollToItem() then clamps to the list's end and shows more of the
        // older side instead.
        const int aboveTarget=std::max(offset,0)+viewportHeight/2+std::max(0,viewportHeight-filledBelow);
        std::vector<Message*> above;
        int filledAbove=0;
        i=anchorIdx;
        while (i>0 && filledAbove<aboveTarget)
        {
            --i;
            above.push_back(build(i,filledAbove));
        }
        first=i;

        messages.assign(above.rbegin(),above.rend());
        messages.insert(messages.end(),below.begin(),below.end());
        for (auto* message : messages)
        {
            messageItems.push_back(message);
        }
    }
    else
    {
        for (const auto& item : items)
        {
            auto message=makeMessage(item);

            messages.push_back(message);
            messageItems.push_back(message);
        }
    }

    // The window starts at the true beginning of the chat when the caller pinned the min marker
    // at (or before) its oldest item -- see adjustMessageList(). A null/unknown marker is smaller
    // than every real sort value, so it never claims it.
    bool startReached=false;
    if (!messageItems.empty())
    {
        auto oldest=std::min_element(messageItems.begin(),messageItems.end(),
            [](const auto& l, const auto& r) { return l.sortValue()<r.sortValue(); });
        startReached=!(minSortValue<oldest->sortValue());
    }

    m_listView->clear();
    adjustMessageList(messages,startReached);

    adjustMessagesSizes(&messages);
    m_listView->loadItems(messageItems);

    // Must run AFTER loadItems(), not before: FlyweightListView::loadItems() calls clear()
    // internally, which resets m_minSortValueSet/m_maxSortValueSet to false -- setting these
    // markers before loadItems() had them silently wiped the moment it ran. With
    // m_maxSortValueSet left false, checkItemCount()'s canFetchAfter is unconditionally true for
    // this mid-history window, so the scroll-driven prefetch never stops requesting newer
    // batches; combined with each batch re-entering adjustMessageList() while genuinely at the
    // end, that used to keep scrolling all the way to the chat's true last message after every
    // jump into old history. Setting the markers here, before scrollToItem(), still lands them
    // well before checkItemCount() ever reads them (that runs off endUpdate()'s deferred
    // viewportUpdated(), not synchronously inside loadItems()).
    m_listView->setMinSortValue(minSortValue);
    m_listView->setMaxSortValue(maxSortValue);

    // valid synchronously right after loadItems(): endUpdate() (called inside loadItems()) runs
    // resizeList() inline, so the anchor's widget is already laid out.
    m_listView->scrollToItem(anchorId,offset);

    return {first,last};
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
bool ChatMessagesView<BaseMessageT,Traits>::scrollToMessage(const Id& id, int offset)
{
    return m_listView->scrollToItem(id,offset);
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
std::optional<int> ChatMessagesView<BaseMessageT,Traits>::messageViewOffset(const Id& id) const
{
    return m_listView->itemViewOffset(id);
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
bool ChatMessagesView<BaseMessageT,Traits>::scrollToMessageEdge(const Id& id, Direction direction)
{
    return m_listView->scrollToItemEdge(id,direction);
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
bool ChatMessagesView<BaseMessageT,Traits>::messageFitsViewport(const Id& id) const
{
    return m_listView->itemFitsViewport(id);
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
bool ChatMessagesView<BaseMessageT,Traits>::highlightMessage(const Id& id, const QString& quote, int quoteOffset)
{
    auto item=m_listView->item(id);
    if (item==nullptr || item->item()==nullptr)
    {
        return false;
    }
    auto* ui=item->item()->ui();
    if (ui==nullptr)
    {
        return false;
    }

    // At most one row highlighted at a time -- clear whatever a previous jump lit, even if it is
    // still fading. QPointer so this is a no-op if that message has since scrolled out of the
    // loaded window and been destroyed.
    if (m_highlightedMessage && m_highlightedMessage!=ui)
    {
        m_highlightedMessage->clearHighlight();
    }

    m_highlightedMessage=ui;
    ui->startHighlight(quote,quoteOffset);
    return true;
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
bool ChatMessagesView<BaseMessageT,Traits>::revealMessageQuote(const Id& id, const QString& quote, int quoteOffset)
{
    auto item=m_listView->item(id);
    if (item==nullptr || item->item()==nullptr)
    {
        return false;
    }
    auto* ui=item->item()->ui();
    auto* viewport=m_listView->viewportFrame();
    if (ui==nullptr || viewport==nullptr || quote.isEmpty())
    {
        return false;
    }

    const auto rect=ui->quoteRect(quote,quoteOffset);
    if (rect.isNull())
    {
        return false;
    }

    // Where the fragment is on screen right now, from the widget's real position -- not assumed
    // from the jump having put the message's top at the viewport's top (it may have been clamped
    // at the end of the list).
    const int viewHeight=viewport->height();
    // Via global coordinates: item widgets are children of the list's inner scrolling widget, not
    // of the viewport frame, so mapTo(viewport) has no ancestor chain to walk.
    const int itemTop=viewport->mapFromGlobal(ui->mapToGlobal(QPoint(0,0))).y();
    const int quoteTop=itemTop+rect.top();
    const int quoteBottom=itemTop+rect.bottom()+1;
    if (quoteTop>=0 && quoteBottom<=viewHeight)
    {
        return false;
    }

    // scrollToItem()'s offset is measured from the message's own top, and is clamped to the
    // list's scroll range. Never negative: that would scroll ABOVE the message, away from it.
    const int offset=qMax(0,rect.top()-viewHeight/4);
    return m_listView->scrollToItem(id,offset);
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::clear()
{
    m_listView->clear();
    m_dateSubtitle->hideNow();
    m_floatingAvatar->hideNow();
    setObscuredAvatarMessage(nullptr);
    updateEmptyState(true);
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::jumpToEdge(Direction direction)
{
    m_listView->jumpToEdge(direction);
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
bool ChatMessagesView<BaseMessageT,Traits>::isBeyondUnloadedTail(const SortValue& value) const
{
    const auto* last=m_listView->lastItem();
    if (last==nullptr)
    {
        return false;
    }
    return last->sortValue()<value && !m_listView->isEndLoaded();
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
bool ChatMessagesView<BaseMessageT,Traits>::isEndLoaded() const
{
    return m_listView->isEndLoaded();
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
bool ChatMessagesView<BaseMessageT,Traits>::isStructurallyConsistent() const
{
    return m_listView->isStructurallyConsistent();
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
bool ChatMessagesView<BaseMessageT,Traits>::unpinEndBelow(const SortValue& value)
{
    if (m_listView->lastItem()==nullptr || !m_listView->hasMaxSortValue())
    {
        return false;
    }
    if (!(m_listView->maxSortValue()<value))
    {
        return false;
    }
    m_listView->resetMaxSortValue();
    return true;
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::adjustCurrentMessagesList()
{
    std::vector<Message*> messages;
    adjustMessageList(messages);
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::insertMessage(const Data& dbItem)
{
    m_listView->beginUpdate();

    doInsertMessage(dbItem);
    adjustCurrentMessagesList();

    m_listView->endUpdate();
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::readjustList()
{
    m_listView->beginUpdate();

    adjustCurrentMessagesList();

    m_listView->endUpdate();
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::doInsertMessage(const Data& dbItem)
{
    auto message=makeMessage(dbItem);
    adjustMesssageSize(message);
    scheduleGeometryAudit();
    if (m_listView->maxSortValue() < message->msg()->sortValue())
    {
        m_listView->setMaxSortValue(message->msg()->sortValue());
    }
    m_listView->insertItem(message);
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::removeMessage(const Id& id)
{
    m_listView->beginUpdate();

    doRemoveMessage(id);
    adjustCurrentMessagesList();

    m_listView->endUpdate();
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::doRemoveMessage(const Id& id)
{
    if (isSelectionMode())
    {
        m_selectedMessages.erase(id);
        emit selectedCountChanged(m_selectedMessages.size());
    }

    // Removing the oldest message of a window that reached the start of history must keep it
    // reached: the marker still points at the removed item, which would read as "older messages
    // may exist" and strip the new oldest item's date separator until a prefetch re-pins it.
    const auto* first=m_listView->firstItem();
    const bool pinNewFirst=first!=nullptr && first->id()==id && m_listView->isBeginLoaded();

    m_listView->removeItem(id);

    if (pinNewFirst)
    {
        auto newFirst=m_listView->firstItem();
        if (newFirst!=nullptr)
        {
            m_listView->setMinSortValue(newFirst->sortValue());
        }
    }
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::reorderMessage(const Id& id)
{
    m_listView->beginUpdate();

    doReorderMessage(id);
    adjustCurrentMessagesList();

    m_listView->endUpdate();
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::doReorderMessage(const Id& id)
{
    m_listView->reorderItem(id);
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
template <typename FieldsT>
void ChatMessagesView<BaseMessageT,Traits>::updateMessage(const Data& dbItem, FieldsT fields)
{
    auto msg=message(Traits::id(dbItem));
    if (msg==nullptr)
    {
        return;
    }

    // Traits::sortValue(dbItem) is not necessarily the same key as msg->sortValue() -- e.g.
    // whitemdesktop's ChatMessage::sortValue() reads chat_msg::sort_oid while its
    // ChatMessageTraits::sortValue() reads at_server::server_oid. Comparing the item's own
    // accessor before and after updateData() keeps both sides on the same key, so a change in
    // one but not the other doesn't spuriously (or silently) skip the required reorder.
    auto oldSortValue=msg->sortValue();

    m_listView->beginUpdate();

    msg->updateData(dbItem,fields);

    // Snapshot the SELECTION's own copy only after updateData() above has replaced msg's
    // underlying chat_msg -- msg->data() (called inside replaceSelectedData()) reads m_msg live,
    // so calling this before updateData() would freeze a stale snapshot (e.g. still Sending) into
    // m_selectedMessages even once the widget itself has moved on to Sent. A caller filtering the
    // selection by send state (whitemdesktop's onForwardRequested()) would otherwise keep
    // rejecting a message that has since actually been sent.
    replaceSelectedData(msg);

    // sortValue() reads the key live from the (now replaced) DU -- see
    // insertItemToContainer()'s own @todo: a live sort-key mutation MUST be paired with
    // reordering the index, or the ordered index silently corrupts.
    if (msg->sortValue() != oldSortValue)
    {
        doReorderMessage(Traits::id(dbItem));
    }
    adjustMesssageSize(msg);

    // The update may have changed the bubble's content (a re-seeded file list, a new caption);
    // check the result once it has settled, see scheduleGeometryAudit().
    scheduleGeometryAudit();

    adjustCurrentMessagesList();

    m_listView->endUpdate();
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
typename ChatMessagesView<BaseMessageT,Traits>::Message* ChatMessagesView<BaseMessageT,Traits>::message(const Id& id) const
{
    auto item=m_listView->item(id);
    if (item==nullptr)
    {
        return nullptr;
    }
    return item->item();
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::mouseMoveEvent(QMouseEvent* event)
{
    // !m_dragTrustSuspect -- see its own doc comment. Confirmed by log capture: after a
    // fullscreen top-level window steals activation mid-click, buttons() keeps reporting
    // LeftButton down on every subsequent plain move indefinitely, so this flag -- not
    // buttons() -- is what actually gates drag-selection once it is set.
    if (!m_dragTrustSuspect && (event->buttons() & Qt::LeftButton))
    {
        auto newPos=event->pos();

        if (newPos.y()<0)
        {
            m_listView->scroll(-10);
            return;
        }
        if (newPos.y()>height())
        {
            m_listView->scroll(10);
            return;
        }

        if (m_lastMousePos.isNull())
        {
            m_lastMousePos=newPos;
            return;
        }
        auto delta=qAbs(m_lastMousePos.y()-newPos.y());
        if (delta<MouseMoveDetectDelta)
        {
            return;
        }

        std::optional<bool> mouseMoveUp;
        mouseMoveUp=m_lastMousePos.y() > newPos.y();
        m_lastMousePos=newPos;

        auto chatMsg=childWidgetAt<AbstractChatMessage>(this,event->pos());
        if (chatMsg)
        {
            // The gesture's first processed message is not where the press happened: the drag
            // began inside the origin's text browser, which swallowed the moves until the
            // pointer was already past it. Process the origin first, as if the drag had crossed
            // it, so it gets selected (and its partial text selection cleared by
            // setSelected()). The "entered a new message" branch below then gives chatMsg the
            // origin's state.
            if (m_pressedMessage)
            {
                if (!m_chatUnderMouse && chatMsg!=m_pressedMessage.get())
                {
                    m_pressedMessage->detectMouseSelection();
                    m_chatUnderMouse=m_pressedMessage;
                }
                m_pressedMessage=nullptr;
            }

            std::optional<bool> forceSelect;
            if (m_chatUnderMouse)
            {
                if (chatMsg!=m_chatUnderMouse.get())
                {
                    m_chatUnderMouse->setSelectDetectionBlocked(false);
                    forceSelect=m_chatUnderMouse->isSelected();
                }
            }

            if (m_mouseMoveUp && mouseMoveUp)
            {
                if (m_mouseMoveUp.value()!=mouseMoveUp.value())
                {
                    forceSelect=!chatMsg->isSelected();
                }
            }

            chatMsg->detectMouseSelection(forceSelect);
            m_chatUnderMouse=chatMsg;
        }
        else
        {
            m_chatUnderMouse=nullptr;
        }

        m_mouseMoveUp=mouseMoveUp;
    }
    else
    {
        m_chatUnderMouse=nullptr;
    }
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::mouseReleaseEvent(QMouseEvent* event)
{
    resetMouseSelectionState();
    QFrame::mouseReleaseEvent(event);
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::resetMouseSelectionState()
{
    m_chatUnderMouse=nullptr;
    m_pressedMessage=nullptr;
    m_lastMousePos=QPoint{};
    m_mouseMoveUp.reset();
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
bool ChatMessagesView<BaseMessageT,Traits>::eventFilter(QObject* watched, QEvent* event)
{
    // See scheduleFloatingAvatarUpdate()'s own doc comment: this is the catch-all trigger that
    // covers scrolls originating outside userScrolledCb/viewportChangedCb (programmatic
    // scrollTo() calls, content-height changes that move rows without changing which item sits
    // at either viewport edge).
    //
    // m_listView!=nullptr guard is load-bearing, not defensive: qApp->installEventFilter(this)
    // above runs before m_listView is constructed, and building the very first SingleShotTimer
    // child of `this` (m_resizeTimer, right below) already sends an event through the
    // application-wide filter chain back into this same eventFilter() -- i.e. this branch can
    // run while the constructor is still between those two lines, with m_listView still null.
    if (m_listView!=nullptr && watched==m_listView->itemsParentWidget() &&
        (event->type()==QEvent::Move || event->type()==QEvent::Resize))
    {
        scheduleFloatingAvatarUpdate();
    }
    // window(), not a cached pointer -- this widget can be reparented into a different
    // top-level window over its lifetime (e.g. a chat page moved between MainWindows), so it
    // must be re-resolved on every event rather than captured once.
    else if (event->type()==QEvent::WindowDeactivate && watched==window())
    {
        resetMouseSelectionState();
        m_dragTrustSuspect=true;
    }
    else if (event->type()==QEvent::MouseButtonPress)
    {
        // Any real press anywhere in the app -- not scoped to this widget or its window --
        // is independent evidence the OS's own mouse-button tracking is sane again (see
        // m_dragTrustSuspect's own doc comment on why that evidence has to come from a fresh
        // press rather than from resetting our own state).
        m_dragTrustSuspect=false;

        // A press inside this view starts a new drag gesture. Reset here rather than relying on
        // mouseReleaseEvent(): when the press lands in a bubble's text browser, that browser
        // accepts the release too, so it never reaches this view.
        auto* w=qobject_cast<QWidget*>(watched);
        auto* mouseEvent=static_cast<QMouseEvent*>(event);
        if (w!=nullptr && (w==this || isAncestorOf(w)) && mouseEvent->button()==Qt::LeftButton)
        {
            resetMouseSelectionState();
            m_pressedMessage=childWidgetAt<AbstractChatMessage>(this,mapFromGlobal(mouseEvent->globalPosition().toPoint()));
        }
    }
    return QFrame::eventFilter(watched,event);
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
ChatMessagesViewItem<BaseMessageT,Traits>* ChatMessagesView<BaseMessageT,Traits>::makeMessage(const Data& data)
{
    // Build the message under the widget it will actually be parented to once inserted (the
    // list view's inner LinkedListView), NOT under m_listView. Insertion reparents anything
    // whose parent differs, and with an app-wide stylesheet in effect every reparent runs
    // QWidgetPrivate::inheritStyle() over the bubble's whole descendant subtree -- i.e. the
    // ensurePolished() below would be redone from scratch a moment later. Building under the
    // final parent also makes that polish resolve QSS against the real ancestor chain, which
    // matters because the size hints it produces are measured right after.
    auto message=m_messageBuilder(data,m_listView->itemsParentWidget());
    Assert(message,"Invalid chat message builder in UI factory");

    // Set BEFORE anything can build a date separator: insertFetched() runs
    // adjustMessageList() (-> setDateSeparatorVisible()) before loadItems(), i.e. before
    // setInsertItemCb() would fire, so installing this in that callback would be too late for
    // the initial load. `this` is the view, which outlives every item it owns.
    message->setDateSectionClickedCb(
        [this](const QDate& date, const QPoint& pos)
        {
            emit dateSectionClicked(date,pos);
        }
    );

    // Group-chat avatar mode -- set before setAlignSent() (both must land before ensurePolished()
    // below, and updateAvatarForced() reads senderAvatarsAlways() alongside alignSent(), so their
    // relative order between themselves does not matter, only that both precede the polish).
    message->ui()->setSenderAvatarsAlways(senderAvatarsAlways());

    // Own (sent) message alignment, as currently resolved by this view (app setting + Auto-mode
    // width check, see AbstractChatMessagesView::effectiveAlignSent()). A no-op for a Received
    // message (isRight() never depends on alignSent there) and cheap to call unconditionally;
    // must happen before ensurePolished() below since it can reorder the bubble/avatar layout.
    message->ui()->setAlignSent(effectiveAlignSent());

    // set selection mode
    if (isSelectionMode())
    {
        message->ui()->setSelectionMode(true);
        replaceSelectedData(message);
    }

    // A message's size hint (and every geometry-related QSS rule feeding it -- min/max-width,
    // padding, ...) is only meaningful after QStyle::polish() has run. Every caller of
    // makeMessage() measures the widget (adjustMessagesSizes()/adjustMesssageSize()) right after
    // this call, so it must be fully polished BEFORE that -- not just the first message ever
    // built, which is all the old m_messageBubbleOuterWidth==0-gated repolish below used to cover.
    // ensurePolished() recurses into every descendant built by the message builder above
    // (including the content sections, already attached at this point) and is idempotent, so
    // calling it unconditionally here is cheap for messages built via ChatMessage::construct(),
    // which already polished its own static chrome.
    message->ui()->ensurePolished();

    // keep message widths assuming that all messages have the same minimum and outer bubble width
    if (m_messageBubbleOuterWidth==0)
    {
        m_messageBubbleOuterWidth=message->ui()->bubbleOuterWidth();
        m_messageMinWidth=message->ui()->minimumWidth();
        // maxMessageWidth() (qproperty-maxMessageWidth, see chat.qss) takes precedence when set --
        // this view's own width is no longer capped (chat.qss dropped that), so without an
        // explicit bubble cap here a message would grow to fill an arbitrarily wide window.
        // Falls back to sampling the first message's own QSS maximumWidth(), same as before.
        m_messageMaxWidth=maxMessageWidth()>0 ? maxMessageWidth() : message->ui()->maximumWidth();
    }

    // Every re-negotiation of this bubble -- including the ones a body requests by itself when
    // its content changes asynchronously (a file row resolved, a caption edited) and so never pass
    // through this view -- is a reason to re-check the geometry once things have settled, see
    // scheduleGeometryAudit(). Null-guarded: not every message type has built its content yet.
    if (auto* content=message->ui()->content())
    {
        connect(
            content,
            &AbstractChatMessageContent::bubbleWidthUpdated,
            this,
            [this]()
            {
                scheduleGeometryAudit();
            }
        );
    }

    // done
    return message;
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::replaceSelectedData(Message* msg)
{
    if (isSelectionMode())
    {
        auto it=m_selectedMessages.find(msg->id());
        if (it!=m_selectedMessages.end())
        {
            msg->ui()->setSelected(true);
            m_selectedMessages.erase(it);
            m_selectedMessages.emplace(msg->id(),msg->data());
        }
    }
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
std::vector<typename Traits::Data> ChatMessagesView<BaseMessageT,Traits>::selectedMessages() const
{
    std::vector<Data> v;
    if (isSelectionMode())
    {
        v.reserve(m_selectedMessages.size());
        for (const auto& item : m_selectedMessages)
        {
            v.emplace_back(item.second);
        }
        std::sort(v.begin(),v.end(),[](const auto& l, const auto& r)
        {
            return Traits::sortValue(l) < Traits::sortValue(r);
        });
    }
    return v;
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::resizeEvent(QResizeEvent* event)
{
    QFrame::resizeEvent(event);

    if (detail::fwlvDebugEnabled())
    {
        std::cerr << "CHAT-DEBUG " << printCurrentDateTime().toStdString()
                   << " ChatMessagesView::resizeEvent() oldSize=" << event->oldSize().width()
                   << "x" << event->oldSize().height()
                   << " newSize=" << event->size().width() << "x" << event->size().height()
                   << std::endl;
    }

    // Auto mode: this view's own width just changed, so re-check whether own messages should
    // flip side. A flip emits effectiveAlignSentChanged(), which applyAlignSentToMessages() is
    // connected to (ctor) -- runs synchronously here, before adjustMessagesSizes() below.
    updateEffectiveAlignSent();

    // Only when the width bubbles are negotiated against actually changed -- see
    // m_lastAdjustedContentWidth. Compared on messageContentWidth() (viewport-based, net of the
    // avatar column), not on this widget's own width: a height change that makes the list's
    // scrollbar appear or disappear still narrows/widens the viewport and still gets a pass, and
    // an alignment flip above has already run its own pass and updated the memo.
    if (messageContentWidth()!=m_lastAdjustedContentWidth)
    {
        adjustMessagesSizes();
    }
    updateHorizontalScrollBarPolicy();

    // The viewport's own height just changed, so the floating avatar's natural bottom-anchored Y
    // (and possibly the clamp against it) did too.
    scheduleFloatingAvatarUpdate();

    // fix resizing artefacts when window is miximized/normalized
    int adjustResizeDelta=30;
    if (qAbs(event->oldSize().width()-event->size().width()) > adjustResizeDelta
        ||
        qAbs(event->oldSize().height()-event->size().height()) > adjustResizeDelta
        )
    {
        if (detail::fwlvDebugEnabled())
        {
            std::cerr << "CHAT-DEBUG " << printCurrentDateTime().toStdString()
                       << " ChatMessagesView::resizeEvent() scheduling adjustMessagesSizes() 50ms"
                       << std::endl;
        }
        m_resizeTimer->shot(50,[this](){
            if (detail::fwlvDebugEnabled())
            {
                std::cerr << "CHAT-DEBUG " << printCurrentDateTime().toStdString()
                           << " ChatMessagesView resizeTimer firing adjustMessagesSizes()" << std::endl;
            }
            // Same width check as the immediate pass above: this follow-up exists for widths that
            // settle late (maximize/normalize), not to redo an identical pass.
            if (messageContentWidth()!=m_lastAdjustedContentWidth)
            {
                adjustMessagesSizes();
            }
        });
    }
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::adjustMessagesSizes(std::vector<Message*>* messages)
{
    if (messages==nullptr)
    {
        auto maxWidth=messageContentWidth();
        m_lastAdjustedContentWidth=maxWidth;
        auto handler=[maxWidth](const auto* item)
        {
            item->widget()->content()->updateBubbleWidth(maxWidth);
            return true;
        };
        m_listView->eachItem(handler);
        updateHorizontalScrollBarPolicy();
    }
    else
    {
        if (messages!=nullptr)
        {
            for (auto& msg : *messages)
            {
                adjustMesssageSize(msg);
            }
        }
    }
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::updateHorizontalScrollBarPolicy()
{
    // Nothing sampled yet (no message built): keep the default policy.
    if (m_messageMinWidth<=0)
    {
        return;
    }

    // Unclamped counterpart of messageContentWidth(): bubbles shrink to fit down to
    // m_messageMinWidth, below that they cannot and the list has to scroll sideways.
    const auto unclamped=m_listView->viewportSize().width() - horizontalTotalMargin(this) - m_messageBubbleOuterWidth;
    const auto policy=(unclamped>=m_messageMinWidth) ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded;
    if (m_listView->horizontalScrollBarPolicy()!=policy)
    {
        m_listView->setHorizontalScrollBarPolicy(policy);
    }
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::adjustMesssageSize(Message* msg)
{
    msg->ui()->content()->updateBubbleWidth(messageContentWidth());
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
int ChatMessagesView<BaseMessageT,Traits>::messageContentWidth() const
{
    auto w=m_listView->viewportSize().width() - horizontalTotalMargin(this) - m_messageBubbleOuterWidth;
    if (w<m_messageMinWidth)
    {
        w=m_messageMinWidth;
    }
    else if (w>m_messageMaxWidth)
    {
        w=m_messageMaxWidth;
    }
    return w;
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::keyPressEvent(QKeyEvent* event)
{
    if (event->matches(QKeySequence::Copy))
    {
        if (isSelectionMode())
        {
            emit copySelectedRequested();
        }
        else
        {
            ChatClipboardText selected;
            // genuinelySelectedClipboardText(), not selectedText() -- a call/error/invitation body
            // synthesizes a summary from selectedText() with nothing actually selected, which
            // would otherwise win this scan over a real selection elsewhere in the list.
            [[maybe_unused]] bool noneSelected=m_listView->eachItem(
                [&selected](const auto* item)
                {
                    selected=item->item()->ui()->genuinelySelectedClipboardText();
                    return selected.plain.isEmpty();
                }
            );

            copyChatTextToClipboard(selected);
        }

        event->ignore();
    }
    return AbstractChatMessagesView::keyPressEvent(event);
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
typename ChatMessagesView<BaseMessageT,Traits>::SortValue ChatMessagesView<BaseMessageT,Traits>::lastViewportSortValue() const
{
    auto lastViewportItem=m_listView->lastViewportItem();
    if (lastViewportItem==nullptr)
    {
        return SortValue{};
    }

    return lastViewportItem->sortValue();
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
typename ChatMessagesView<BaseMessageT,Traits>::Id ChatMessagesView<BaseMessageT,Traits>::lastViewportSeqId() const
{
    auto lastViewportItem=m_listView->lastViewportItem();
    if (lastViewportItem==nullptr)
    {
        return Id{};
    }

    const auto* item=lastViewportItem->item();
    if (item==nullptr)
    {
        return Id{};
    }
    return item->seqId();
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
typename ChatMessagesView<BaseMessageT,Traits>::SortValue ChatMessagesView<BaseMessageT,Traits>::firstViewportSortValue() const
{
    auto firstViewportItem=m_listView->firstViewportItem();
    if (firstViewportItem==nullptr)
    {
        return SortValue{};
    }

    return firstViewportItem->sortValue();
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::setHistoryIncomplete(bool enable)
{
    if (m_historyIncomplete==enable)
    {
        return;
    }
    m_historyIncomplete=enable;

    // the date separator and sender header of the oldest row, and the boundaries, depend on it
    readjustList();
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::setTopBoundary(bool enable, const QString& text, bool clickable)
{
    if (m_topBoundary.enabled==enable && m_topBoundary.text==text && m_topBoundary.clickable==clickable)
    {
        return;
    }
    m_topBoundary.enabled=enable;
    m_topBoundary.text=text;
    m_topBoundary.clickable=clickable;
    readjustList();
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::setGapBoundary(const Id& id, const QString& text, bool clickable)
{
    if (m_gapBoundary.enabled && m_gapBoundaryId.has_value() && *m_gapBoundaryId==id
        && m_gapBoundary.text==text && m_gapBoundary.clickable==clickable)
    {
        return;
    }
    m_gapBoundaryId=id;
    m_gapBoundary.enabled=true;
    m_gapBoundary.text=text;
    m_gapBoundary.clickable=clickable;
    readjustList();
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::clearGapBoundary()
{
    if (!m_gapBoundary.enabled && !m_gapBoundaryId.has_value())
    {
        return;
    }
    m_gapBoundary=BoundaryLook{};
    m_gapBoundaryId.reset();
    readjustList();
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::setHistoryFloor(const SortValue& floor, const QString& text)
{
    if (m_historyFloor.has_value() && *m_historyFloor==floor && m_historyFloorText==text)
    {
        return;
    }
    m_historyFloor=floor;
    m_historyFloorText=text;
    readjustList();
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::clearHistoryFloor()
{
    if (!m_historyFloor.has_value())
    {
        return;
    }
    m_historyFloor.reset();
    m_historyFloorText.clear();
    readjustList();
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
bool ChatMessagesView<BaseMessageT,Traits>::isEmptyList() const
{
    return m_listView->itemCount()==0;
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::updateEmptyState(bool empty)
{
    if (m_wasEmpty==empty)
    {
        return;
    }
    m_wasEmpty=empty;
    emit emptyChanged(empty);
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
typename ChatMessagesView<BaseMessageT,Traits>::SortValue ChatMessagesView<BaseMessageT,Traits>::firstSortValue() const
{
    const auto* first=m_listView->firstItem();
    if (first==nullptr)
    {
        return SortValue{};
    }
    return first->sortValue();
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::setUnreadMessageCount(const QString& count)
{
    auto jumpControl=m_listView->jumpEdgeControl();
    if (jumpControl!=nullptr)
    {
        jumpControl->setBadgeText(count);
        m_listView->updateJumpEdgeVisibility();
    }
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
bool ChatMessagesView<BaseMessageT,Traits>::eachMessage(MessageHandler handler)
{
    return m_listView->eachItem(
        [handler](const auto* item)
        {
            return handler(item->item());
        }
    );
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
bool ChatMessagesView<BaseMessageT,Traits>::rEachMessage(MessageHandler handler)
{
    return m_listView->rEachItem(
        [handler](const auto* item)
        {
            return handler(item->item());
        }
    );
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::applyAlignSentToMessages()
{
    auto align=effectiveAlignSent();
    Message* anyMessage=nullptr;
    eachMessage(
        [align,&anyMessage](Message* msg)
        {
            msg->ui()->setAlignSent(align);
            anyMessage=msg;
            return true;
        }
    );
    if (anyMessage!=nullptr)
    {
        // A message's own bubbleOuterWidth() (its avatar column's contribution) can change with
        // alignment -- see ChatMessage::updateAlignment()'s avatar-forcing, which widens the
        // avatar column once own and received messages share the same side. makeMessage() only
        // ever samples m_messageBubbleOuterWidth once, from the very first message ever built, so
        // that cached value can now be stale; refresh it from any already-updated message (they
        // all share the same alignment, so any one will do) before resizing bubbles against it.
        // Covers a plain setAlignSentMode() call too (e.g. the Appearance setting), not just a
        // resize -- resizeEvent()'s own adjustMessagesSizes() call right after this fires
        // (effectiveAlignSentChanged() is a direct, same-thread connection) is otherwise the only
        // path that would pick this up, and it never runs on a setting change alone.
        m_messageBubbleOuterWidth=anyMessage->ui()->bubbleOuterWidth();
        adjustMessagesSizes();
    }
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::applySenderAvatarsAlwaysToMessages()
{
    auto enable=senderAvatarsAlways();
    Message* anyMessage=nullptr;
    eachMessage(
        [enable,&anyMessage](Message* msg)
        {
            msg->ui()->setSenderAvatarsAlways(enable);
            anyMessage=msg;
            return true;
        }
    );
    if (anyMessage!=nullptr)
    {
        // Same reasoning as applyAlignSentToMessages()'s identical refresh: entering/leaving
        // group-chat mode changes every row's forced avatar column width
        // (ChatMessage::updateAvatarForced()), so the cached m_messageBubbleOuterWidth sampled
        // from the very first message ever built can now be stale.
        m_messageBubbleOuterWidth=anyMessage->ui()->bubbleOuterWidth();
        adjustMessagesSizes();
    }
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::onUserScrolled()
{
    // Not gated on m_dateSubtitleEnabled -- the floating avatar has its own independent enable
    // flag (m_floatingAvatarEnabled, checked inside scheduleFloatingAvatarUpdate()/
    // updateFloatingAvatar()).
    scheduleFloatingAvatarUpdate();

    if (!m_dateSubtitleEnabled)
    {
        return;
    }

    updateDateSubtitleText();
    updateDateSubtitleOcclusion();
    m_dateSubtitle->notifyScrolled();
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::updateDateSubtitleText()
{
    auto item=m_listView->firstViewportItem();
    if (item==nullptr)
    {
        return;
    }

    // the section date of the row, not its own date: a row of an earlier date inside a later section reads as that section
    auto dt=item->item()->msg()->dateTime();
    const auto sectionDate=item->item()->sectionDate();
    if (sectionDate.isValid() && sectionDate!=dt.date())
    {
        dt=QDateTime{sectionDate,dt.time()};
    }
    bool withYear=dt.date().year()!=QDate::currentDate().year();
    m_dateSubtitle->setDateTime(dt,withYear);
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::updateDateSubtitleOcclusion()
{
    if (!m_dateSubtitleEnabled)
    {
        return;
    }

    // The subtitle's own rect, inflated by its configured slack. Kept current even while the
    // pill itself is hidden -- updateDateSubtitleText() above already repositioned it for the
    // current topmost message before this runs.
    auto* subtitlePill=m_dateSubtitle->section()!=nullptr
                            ? m_dateSubtitle->section()->clickableWidget()
                            : nullptr;
    if (subtitlePill==nullptr)
    {
        return;
    }

    auto margin=m_dateSubtitle->occlusionMargin();
    auto subtitleTopLeft=subtitlePill->mapToGlobal(QPoint{0,0});
    QRect subtitleRect{subtitleTopLeft,subtitlePill->size()};
    subtitleRect.adjust(0,-margin,0,margin);

    bool occluded=false;
    auto* viewportFrame=m_listView->viewportFrame();

    m_listView->eachItem(
        [&occluded,&subtitleRect,viewportFrame](const auto* item) -> bool
        {
            auto* sep=item->item()->ui()->topSeparator();
            if (sep==nullptr)
            {
                return true;
            }

            auto* dateSection=sep->section(AbstractChatSeparatorSection::TypeDate);
            if (dateSection==nullptr || !dateSection->isVisibleTo(viewportFrame))
            {
                return true;
            }

            auto* pill=dateSection->clickableWidget();
            if (pill==nullptr)
            {
                pill=dateSection;
            }

            auto pillTopLeft=pill->mapToGlobal(QPoint{0,0});
            QRect pillRect{pillTopLeft,pill->size()};

            if (pillRect.top()>subtitleRect.bottom())
            {
                // Items are visited top to bottom -- nothing further down can overlap either.
                return false;
            }

            if (pillRect.intersects(subtitleRect))
            {
                occluded=true;
                return false;
            }

            return true;
        }
    );

    m_dateSubtitle->setOccluded(occluded);
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::showEvent(QShowEvent* event)
{
    QFrame::showEvent(event);
    scheduleFloatingAvatarUpdate();
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::scheduleFloatingAvatarUpdate()
{
    // Every trigger of the floating avatar (scroll, viewport change, the view being shown, list
    // adjustments) is also a moment after which the rows on screen may have changed -- see
    // scheduleGeometryAudit(). Before the floating-avatar early returns below: those depend on
    // avatar settings, which have nothing to do with whether a bubble is clipped. Null-safe for
    // the same construction-order reason as m_floatingAvatarTimer's own guard.
    scheduleGeometryAudit();

    // m_floatingAvatarTimer==nullptr guard is load-bearing: this can be reached (via the
    // application-wide event filter installed in the ctor, or via a synchronous
    // setUserScrolledCb()/setViewportChangedCb() callback the flyweight list view's own setup
    // calls trigger) while the constructor is still between creating m_listView and creating
    // m_floatingAvatarTimer/m_floatingAvatar a few lines later.
    if (!m_floatingAvatarEnabled || m_floatingAvatarBlocked || m_floatingAvatarTimer==nullptr)
    {
        return;
    }

    // 0 ms, restart=false: coalesces a burst of triggers describing the same scroll frame
    // (userScrolledCb, viewportChangedCb, the itemsParentWidget() Move/Resize event filter) into
    // one recompute on the next event-loop turn -- same pattern FlyweightListView_p::
    // informViewportUpdated() uses for its own viewportChangedCb. Deferring also means this runs
    // after beginUpdate()/endUpdate() has settled geometry when triggered from
    // adjustMessageList().
    m_floatingAvatarTimer->shot(0,[this](){updateFloatingAvatar();});
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::scheduleGeometryAudit()
{
    // m_inGeometryAudit: the audit's own repairs re-negotiate bubbles synchronously (each emits
    // bubbleWidthUpdated), which must not keep re-arming the very audit that is running -- the
    // follow-up verification pass is scheduled explicitly at the end of auditGeometry() instead.
    if (m_geometryAuditTimer==nullptr || m_inGeometryAudit)
    {
        return;
    }

    // restart=true: wait for a QUIET 300 ms, so the check never runs in the middle of a burst of
    // inserts/scrolls whose half-applied state would only produce false alarms.
    m_geometryAuditTimer->shot(300,[this](){auditGeometry();},true);
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::auditGeometry()
{
    // A hidden page is not laid out by Qt, so there is nothing meaningful to compare; its rows are
    // settled by their own showEvent() and this view's showEvent() schedules a fresh audit.
    if (!isVisible() || window()==nullptr || !window()->isVisible())
    {
        return;
    }

    // Heartbeat: while the view is shown, check again every 2 s even if nothing triggers it. A
    // height change can arrive without any of the triggers of scheduleGeometryAudit() (an async
    // file/voice update), and a bubble clipped that way stayed clipped until a resize. Any trigger
    // still restarts the timer at 300 ms; a hidden view stops the heartbeat by the return above,
    // and showEvent() starts it again. Cheap: a few comparisons per row on screen.
    auto armHeartbeat=[this]()
    {
        constexpr int HeartbeatMs=2000;
        m_geometryAuditTimer->shot(HeartbeatMs,[this](){auditGeometry();},true);
    };

    auto* first=m_listView->firstViewportItem();
    auto* last=m_listView->lastViewportItem();
    if (first==nullptr || last==nullptr)
    {
        m_geometryAuditStreak=0;
        armHeartbeat();
        return;
    }

    // Rows currently on screen, collected first and repaired afterwards: a repair re-activates
    // layouts and must not run inside the container's own iteration.
    struct Problem
    {
        QPointer<AbstractChatMessage> row;
        QString description;
    };
    std::vector<Problem> problems;

    bool inRange=false;
    m_listView->eachItem(
        [&](const auto* item) -> bool
        {
            if (item==first)
            {
                inRange=true;
            }
            if (inRange)
            {
                auto* row=item->widget();
                if (row!=nullptr && !row->visibleRegion().isEmpty())
                {
                    auto description=row->checkGeometry();
                    if (description.isEmpty())
                    {
                        m_geometryReported.erase(row);
                    }
                    else
                    {
                        // Already repaired and reported with this very finding, and it is still
                        // there: repairGeometry() cannot fix it, so repeating it on every audit
                        // would only add churn and noise.
                        auto it=m_geometryReported.find(row);
                        if (it==m_geometryReported.end() || it->second!=description)
                        {
                            problems.push_back(Problem{QPointer<AbstractChatMessage>{row},std::move(description)});
                        }
                    }
                }
            }
            // stop after the last row on screen
            return item!=last;
        }
    );

    if (problems.empty())
    {
        m_geometryAuditStreak=0;
        armHeartbeat();
        return;
    }

    m_inGeometryAudit=true;
    for (auto& problem : problems)
    {
        if (problem.row.isNull())
        {
            continue;
        }
        problem.row->repairGeometry();

        // The soft repair re-negotiates at the SAME width, which keeps whatever a section cached
        // for that width. Resizing the window is what users found to fix a clipped file/voice
        // bubble, so if the row is still wrong, do what a resize does: negotiate at another width
        // and back. It may flicker once, which is better than a bubble that stays cut off.
        // Only for a finding inside the bubble: the bubble is resized synchronously, so one that
        // is still there is real, while the row and its frames may take one more event-loop turn
        // to follow (the verification pass below sees them).
        auto bubbleStillWrong=[](const QString& finding)
        {
            return finding.startsWith(QLatin1String("bubble-short"))
                   || finding.startsWith(QLatin1String("bottom-row-out"))
                   || finding.startsWith(QLatin1String("content-clipped"));
        };
        QString hardRepair;
        if (!problem.row.isNull() && problem.row->content()!=nullptr
            && bubbleStillWrong(problem.row->checkGeometry()))
        {
            const auto width=messageContentWidth();
            problem.row->content()->updateBubbleWidth(width-1);
            problem.row->content()->updateBubbleWidth(width);
            problem.row->repairGeometry();
            const auto after=problem.row->checkGeometry();
            hardRepair=after.isEmpty()
                ? QStringLiteral(" [soft repair failed, hard repair fixed it]")
                : QStringLiteral(" [soft and hard repairs failed, still: %1]").arg(after);
        }
        if (problem.row.isNull())
        {
            continue;
        }

        if (m_geometryReported.size()>64)
        {
            m_geometryReported.clear();
        }
        m_geometryReported[problem.row.data()]=problem.description;

        // Report at most 5 per minute per view: one stubborn row re-found by every pass must not
        // flood the log, and the first few lines already name the layer that drifted.
        const auto now=std::chrono::steady_clock::now();
        while (!m_geometryReportTimes.empty() && now-m_geometryReportTimes.front()>std::chrono::minutes(1))
        {
            m_geometryReportTimes.pop_front();
        }
        if (m_geometryReportTimes.size()<5)
        {
            m_geometryReportTimes.push_back(now);
            auto text=QStringLiteral("chat message geometry repaired by the delayed audit: ")+problem.description+hardRepair;
            if (m_geometryRepairCb)
            {
                m_geometryRepairCb(text);
            }
            else
            {
                qWarning().noquote() << text;
            }
        }
    }
    m_inGeometryAudit=false;

    // One verification pass after a repair, because a repair can itself leave something for a later
    // event-loop turn (a posted LayoutRequest). Bounded: a problem repairGeometry() cannot fix
    // would otherwise be re-found and re-repaired forever.
    constexpr int MaxAuditStreak=3;
    if (++m_geometryAuditStreak<=MaxAuditStreak)
    {
        scheduleGeometryAudit();
    }
    else
    {
        armHeartbeat();
    }
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::updateFloatingAvatar()
{
    // Blocked check repeated here, not just in scheduleFloatingAvatarUpdate(): an update queued
    // just before the block started would otherwise still fire inside it.
    if (!m_floatingAvatarEnabled || m_floatingAvatarBlocked)
    {
        return;
    }

    // mapToGlobal() below is meaningless before the window is actually mapped -- e.g.
    // adjustMessageList() can schedule an update while the chat page is still hidden.
    if (!isVisible() || window()==nullptr || !window()->isVisible())
    {
        return;
    }

    // Requirement: the only gate is whether avatars are shown at all under the current
    // avatar-visibility mode -- the view-level mirror of the `avatarsForced` half of
    // ChatMessage::updateAvatarForced(), deliberately WITHOUT its isLastInBatch() half: this
    // floats for the bottom-most visible message wherever it sits in its batch. senderAvatarsAlways()
    // (group chats) forces the column regardless of effectiveAlignSent(), exactly as
    // updateAvatarForced()'s own avatarsForced does.
    const bool avatarsForced=(effectiveAlignSent()==AbstractChatMessage::AlignSent::Left)
                             || senderAvatarsAlways();
    if (!avatarsForced)
    {
        m_floatingAvatar->setWanted(false);
        setObscuredAvatarMessage(nullptr);
        return;
    }

    auto* bottomItem=m_listView->lastViewportItem();
    if (bottomItem==nullptr)
    {
        m_floatingAvatar->setWanted(false);
        setObscuredAvatarMessage(nullptr);
        return;
    }
    auto* bottomMsg=bottomItem->widget();
    // A row whose content is hidden (an informational line drawn as its top separator) has no
    // avatar column to stand in for.
    if (bottomMsg==nullptr || bottomMsg->avatarColumnWidget()==nullptr || !bottomMsg->isContentVisible())
    {
        m_floatingAvatar->setWanted(false);
        setObscuredAvatarMessage(nullptr);
        return;
    }

    // In senderAvatarsAlways() mode with sent messages still on the right, only INCOMING batches
    // carry an avatar at all (ChatMessage::updateAvatarForced()'s avatarShown excludes an own
    // message there) -- an outgoing bottom row has no avatar of its own to stand in for, and
    // setMessage() below copies path/name off whatever row it is handed, which would otherwise
    // float OUR OWN avatar in the left column beside right-aligned bubbles.
    if (senderAvatarsAlways() && effectiveAlignSent()!=AbstractChatMessage::AlignSent::Left
        && !bottomMsg->isIncoming())
    {
        m_floatingAvatar->setWanted(false);
        setObscuredAvatarMessage(nullptr);
        return;
    }

    // Walk the loaded window (bounded, early-exiting) both ways starting from bottomMsg to find
    // its batch's head (isFirstInBatch()) and its own tail (isLastInBatch()). eachItem()/
    // rEachItem() iterate the whole flyweight-loaded window in sort order, not just the visible
    // rows, so both walks skip everything before bottomMsg is reached.
    AbstractChatMessage* headMsg=nullptr;
    AbstractChatMessage* tailMsg=nullptr;

    bool reached=false;
    m_listView->rEachItem(
        [&](const auto* item) -> bool
        {
            auto* m=item->widget();
            if (m==nullptr)
            {
                return true;
            }
            if (!reached)
            {
                if (m!=bottomMsg)
                {
                    return true;
                }
                reached=true;
            }
            headMsg=m;
            return !m->isFirstInBatch();
        }
    );

    reached=false;
    m_listView->eachItem(
        [&](const auto* item) -> bool
        {
            auto* m=item->widget();
            if (m==nullptr)
            {
                return true;
            }
            if (!reached)
            {
                if (m!=bottomMsg)
                {
                    return true;
                }
                reached=true;
            }
            tailMsg=m;
            return !m->isLastInBatch();
        }
    );
    // headMsg not reaching the true batch head (it runs off the top of the loaded window) is
    // harmless: it ends up as the topmost loaded row, whose bubble top is far above the
    // viewport, so the qMax() clamp in ChatFloatingAvatar::updatePosition() picks the natural
    // bottom position anyway. tailMsg==nullptr cannot actually happen -- adjustMessageList()
    // always forces isLastInBatch(true) on the last loaded row -- but is guarded below regardless.

    auto* viewportFrame=m_listView->viewportFrame();

    // A row that actually carries a visible anchored avatar, reported as two rects in viewport
    // coordinates: the avatar image's own, and the whole row's. Both stay valid while the row is
    // setAvatarObscured(), because obscuring works on opacity and leaves the widget in its
    // layout -- see ChatMessageAvatar::setAvatarObscured().
    struct AvatarRects
    {
        QRect avatar;
        QRect row;
    };
    auto avatarRects=[&viewportFrame](AbstractChatMessage* msg) -> std::optional<AvatarRects>
    {
        if (msg==nullptr)
        {
            return std::nullopt;
        }
        auto* anchored=msg->avatarWidget();
        if (anchored==nullptr || !anchored->isVisibleTo(viewportFrame))
        {
            return std::nullopt;
        }
        return AvatarRects{
            QRect{viewportFrame->mapFromGlobal(anchored->mapToGlobal(QPoint{0,0})),
                  anchored->size()},
            QRect{viewportFrame->mapFromGlobal(msg->mapToGlobal(QPoint{0,0})),msg->size()}
        };
    };

    // Horizontal placement: centre of the bottom-most message's avatar COLUMN (laid out on every
    // row regardless of whether that row's own avatar image is shown), not its avatar image
    // (position-less on a row whose avatar is suppressed by isAvatarVisible()).
    auto* column=bottomMsg->avatarColumnWidget();
    QRect columnRect{viewportFrame->mapFromGlobal(column->mapToGlobal(QPoint{0,0})),column->size()};

    // Vertical clamp: the batch head's bubble top, so the floating avatar never rises above it
    // (ChatFloatingAvatar::updatePosition() pushes DOWN to this, never up).
    int clampTopY=0;
    if (headMsg!=nullptr && headMsg->content()!=nullptr)
    {
        auto* bubble=headMsg->content();
        clampTopY=viewportFrame->mapFromGlobal(bubble->mapToGlobal(QPoint{0,0})).y();
    }

    // ...and the opposite bound: never sink below the batch tail's own anchored avatar, so the
    // two land exactly on top of each other once that row is far enough in.
    auto tailRects=avatarRects(tailMsg);
    std::optional<int> anchoredTopY;
    if (tailRects.has_value())
    {
        anchoredTopY=tailRects->avatar.top();
    }

    m_floatingAvatar->setMessage(bottomMsg);
    m_floatingAvatar->setTargetColumn(columnRect.left(),columnRect.width());
    m_floatingAvatar->setClampTopY(clampTopY);
    m_floatingAvatar->setAnchoredTopY(anchoredTopY);
    m_floatingAvatar->setWanted(true);

    // Now that it is positioned, hide the avatar of the row it is standing in for, and release it
    // again once it has moved off -- both instantly, so the swap between the two is not visible.
    //
    // ONLY that row is ever a candidate. An earlier cut also offered the previous batch's tail
    // here, as a guard against drawing over an avatar already on screen at a batch boundary, but
    // that avatar belongs to a different batch -- in a personal chat, to the other party -- so
    // hiding it leaves that batch with no avatar at all while this copy shows someone else's.
    // It is also unreachable by construction: clampTopY below keeps this copy at or under the
    // batch head's bubble top, and the previous batch's row ends above that.
    //
    // Tested against the whole ROW, not against that row's avatar rect: the copy stops at its
    // resting place while the row keeps sliding, so once the row's own avatar has slid below the
    // copy the two rects no longer meet even though the copy is still standing in for exactly
    // that row. Releasing there put both on screen at once, the real one peeking out just below
    // the floating one, until the row finally left the viewport.
    QRect floatingRect=m_floatingAvatar->geometry().adjusted(0,-m_floatingAvatar->occlusionMargin(),
                                                             0,m_floatingAvatar->occlusionMargin());
    AbstractChatMessage* messageToObscure=nullptr;
    if (tailRects.has_value() && tailRects->row.intersects(floatingRect))
    {
        messageToObscure=tailMsg;
    }
    setObscuredAvatarMessage(messageToObscure);
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::blockFloatingAvatar()
{
    // Same construction-order caveat as scheduleFloatingAvatarUpdate(): effectiveAlignSentChanged()
    // can fire from the first resizeEvent(), which may land before these are built.
    if (m_floatingAvatarBlockTimer==nullptr || m_floatingAvatar==nullptr)
    {
        return;
    }

    // Back to the resting state on both sides at once: the copy off screen, every row showing
    // its own avatar again.
    m_floatingAvatar->hideNow();
    setObscuredAvatarMessage(nullptr);

    // Anything already queued for this frame was derived from the PREVIOUS alignment.
    m_floatingAvatarTimer->cancel();

    m_floatingAvatarBlocked=true;
    m_floatingAvatarBlockTimer->shot(
        static_cast<size_t>(m_floatingAvatar->modeChangeBlockMs()),
        [this]()
        {
            m_floatingAvatarBlocked=false;
            scheduleFloatingAvatarUpdate();
        },
        // restart=true: a second flip inside the window (a drag-resize crossing
        // alignSentLeftWidth back and forth) restarts the full settle delay rather than letting
        // the first one's deadline expire mid-relayout.
        true
    );
}

//--------------------------------------------------------------------------

template <typename BaseMessageT,typename Traits>
void ChatMessagesView<BaseMessageT,Traits>::setObscuredAvatarMessage(AbstractChatMessage* msg)
{
    if (m_obscuredAvatarMsg==msg)
    {
        return;
    }

    if (m_obscuredAvatarMsg!=nullptr)
    {
        m_obscuredAvatarMsg->setAvatarObscured(false);
    }
    m_obscuredAvatarMsg=msg;
    if (m_obscuredAvatarMsg!=nullptr)
    {
        m_obscuredAvatarMsg->setAvatarObscured(true);
    }
}

//--------------------------------------------------------------------------

}

#endif // UISE_DESKTOP_CHATMESSAGESVIEW_IPP
