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

/** @file uise/desktop/detail/flyweightlistview_p.ipp
*
*  Contains detail implementation of FlyweightListView_p.
*
*/

/****************************************************************************/

#ifndef UISE_DESKTOP_FLYWEIGHTLISTVIEW_P_IPP
#define UISE_DESKTOP_FLYWEIGHTLISTVIEW_P_IPP

#include <algorithm>
#include <cstddef>
#include <limits>
#include <set>
#include <type_traits>

#include <QApplication>
#include <QResizeEvent>
#include <QStyle>

#include <uise/desktop/utils/datetime.hpp>
#include <uise/desktop/utils/directchildwidget.hpp>


#include <uise/desktop/detail/flyweightlistview_p.hpp>

//#define UISE_DESKTOP_FLYWEIGHTLISTVIEW_DEBUG

#ifdef _MSC_VER

#pragma warning(push)
#pragma warning(disable : 4267) // disable size_t to int warnings

#endif

UISE_DESKTOP_NAMESPACE_BEGIN

//--------------------------------------------------------------------------

namespace detail {

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
FlyweightListView_p<ItemT,OrderComparer,IdComparer>::FlyweightListView_p(
        FlyweightListView<ItemT,OrderComparer,IdComparer>* view,
        size_t prefetchItemWindowHint,
        OrderComparer orderComparer,
        IdComparer idComparer
    ) : m_obj(view),
        m_vbarHolder(nullptr),
        m_hbarHolder(nullptr),
        m_vbar(nullptr),
        m_hbar(nullptr),
        m_view(nullptr),
        m_prefetchItemWindow(prefetchItemWindowHint),
        m_prefetchItemWindowHint(prefetchItemWindowHint),
        m_llist(nullptr),
        m_enableFlyweight(true),
        m_stick(Direction::END),
        m_listSize(QSize(0,0)),
        m_firstViewportItemID(ItemT::defaultId()),
        m_firstViewportSortValue(ItemT::defaultSortValue()),
        m_lastViewportItemID(ItemT::defaultId()),
        m_lastViewportSortValue(ItemT::defaultSortValue()),
        m_atBegin(true),
        m_atEnd(true),
        m_firstWidgetPos(0),
        m_lastWidgetEdge(0),
        m_firstItem(nullptr),
        m_lastItem(nullptr),
        m_singleStep(10),
        m_pageStep(FlyweightListView<ItemT>::DefaultPageStep),
        m_minPageStep(FlyweightListView<ItemT>::DefaultPageStep),
        m_wheelOffsetAccumulated(0.0f),
        m_wheelOffsetAccumulatedOther(0.0f),
        m_ignoreUpdates(false),
        m_cleared(false),
        m_maxSortValue(ItemT::defaultSortValue()),
        m_minSortValue(ItemT::defaultSortValue()),
        m_maxSortValueSet(false),
        m_minSortValueSet(false),
        m_vbarPolicy(Qt::ScrollBarAsNeeded),
        m_hbarPolicy(Qt::ScrollBarAsNeeded),
        m_scrollWheelHorizontal(true),
        m_items(
          boost::make_tuple(
            boost::make_tuple(OrderIdxFn{},orderComparer),
            boost::make_tuple(IdIdxFn{},std::move(idComparer))
          )
        ),
        m_orderComparer(orderComparer),
        m_prefetchScreenCount(FlyweightListView<ItemT>::PrefetchScreensCountHint),
        m_prefetchThresholdRatio(FlyweightListView<ItemT>::PrefetchThresholdRatio),
        m_maxHiddenRatio(FlyweightListView<ItemT>::MaxHiddenRatio),
        m_enableJumpEdgeControl(true),
        m_jumpEdge(nullptr),
        m_jumpEdgeOffset(FlyweightListView<ItemT>::DefaultJumpEdgeXOffset,FlyweightListView<ItemT>::DefaultJumpEdgeYOffset),
        m_jumpEdgeInvisibleItemCount(FlyweightListView<ItemT>::DefaultJumpInvisibleItemCount),
        m_jumpEdgeForceVisible(false),
        m_pendingViewportChangedInform(false),
        m_lastInformedListPos(0),
        m_itemsAlignment(FlyweightListViewAlignment::Center),
        m_firstShowDone(false),
        m_applyingScrollBarsTransition(false)
{
    m_currentBatchCountBefore=0;
    m_currentBatchCountAfter=0;
    m_smooth.durationMs=FlyweightListView<ItemT>::DefaultSmoothFollowDurationMs;
    m_smoothTicker.setHandler(
        [this](int dtMs)
        {
            onSmoothFollowTick(dtMs);
        }
    );
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
FlyweightListView_p<ItemT,OrderComparer,IdComparer>::~FlyweightListView_p()
{
    resetCallbacks();
    clear();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::resetCallbacks()
{
    m_removeItemCb=decltype(m_removeItemCb){};
    m_requestItemsCb=decltype(m_requestItemsCb){};
    m_viewportChangedCb=decltype(m_viewportChangedCb){};
    m_itemRangeChangedCb=decltype(m_itemRangeChangedCb){};
    m_userScrolledCb=decltype(m_userScrolledCb){};
    m_homeRequestCb=decltype(m_homeRequestCb){};
    m_endRequestCb=decltype(m_endRequestCb){};
    m_insertItemCb=decltype(m_insertItemCb){};
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::setupUi()
{
    auto vlayout=Layout::vertical(m_obj);

    auto middleFrame=new QFrame(m_obj);
    middleFrame->setObjectName("uiseFlyweightListViewM");
    vlayout->addWidget(middleFrame,1);
    m_hbarHolder=new ScrollBarHolder(Qt::Horizontal,m_obj);
    m_hbar=m_hbarHolder->bar();
    m_hbarHolder->setVisible(false);
    vlayout->addWidget(m_hbarHolder);
    auto hlayout=Layout::horizontal(middleFrame);

    m_view=new QFrame(middleFrame);
    m_view->setObjectName("uiseFlyweightListViewV");
    hlayout->addWidget(m_view,1);
    QFrame* paddingFrame=new QFrame(middleFrame);
    paddingFrame->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Preferred);
    hlayout->addWidget(paddingFrame);
    m_vbarHolder=new ScrollBarHolder(Qt::Vertical,middleFrame);
    m_vbar=m_vbarHolder->bar();
    m_vbarHolder->setVisible(false);
    hlayout->addWidget(m_vbarHolder);

    // Fade the handle out when the mouse is elsewhere and only flash it back in on an actual
    // user scroll -- see notifyUserScrolled() call sites in scroll()/onOtherSbarChanged()/
    // keyPressEvent(), and ScrollBarHolder's own class doc comment for why a permanently
    // installed QGraphicsOpacityEffect is safe on these holders specifically. m_obj (not m_view)
    // is the hover target so hovering directly over the bars themselves also counts -- Qt
    // delivers Enter/Leave to every ancestor whose boundary the cursor actually crossed, so
    // entering anywhere inside m_obj (including onto a child bar at its edge) still reaches it.
    m_vbarHolder->setHoverTarget(m_obj);
    m_vbarHolder->setAutoHide(true);
    m_hbarHolder->setHoverTarget(m_obj);
    m_hbarHolder->setAutoHide(true);

    m_view->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
    m_view->setFocusPolicy(Qt::StrongFocus);

    m_llist=new LinkedListView(m_view);
    m_llist->setFocusProxy(m_view);

    // REVERTED 2026-08-26 (see todo-chat-scroll-drift-on-history-prefetch.md "Round 4: found and
    // reverted"): this connection was added believing it was safe because the work it triggers
    // (m_informViewportUpdateTimer/m_checkItemCountTimer) is deferred -- but viewportUpdated()'s
    // FIRST action, keepCurrentConfiguration(), is NOT deferred, and it overwrites m_atEnd/
    // m_atBegin/m_firstWidgetPos synchronously. resizeList() relies on those staying exactly as
    // they were *before* its own m_llist->resize() call, so compensateSizeChange() (called right
    // after) can correctly decide "was the view at the edge before this specific change." Since
    // resize() synchronously emits resized() before returning, this connection refreshed that
    // state in between resizeList()'s own resize() and compensateSizeChange() calls -- so
    // compensateSizeChange() saw the *post*-growth, transiently-not-at-end geometry (the
    // compensating move hadn't happened yet) instead of the correct *pre*-growth snapshot, took
    // the anchor-preserving branch instead of the true-edge snap, and left the list permanently
    // short of the real end by however much the triggering resize grew it. Confirmed via
    // UISE_FWLV_CHECK=1 trace: m_atEnd read 1 going into resizeList(), then flipped to 0 by a
    // keepCurrentConfiguration() call sandwiched between the resize and the compensate, which
    // then took the wrong branch. The two other m_llist->resize() call sites do not need this
    // wiring: onViewportResized() already calls viewportUpdated() itself right after its own
    // resize, and clear()'s resize runs under blockSignals(true) so this would not have fired
    // there anyway. No remaining call site benefits from this connection; only resizeList() was
    // harmed by it.

    updatePageStep();
    resizeList("setupUi");

    m_qobjectHelper.setListResizeHandler([this](){onListContentResized();});

    // Synchronous counterpart to onListContentResized()'s deferred 0 ms path below: when an
    // already-displayed item widget changes size in place (e.g. a reaction chip landing on a
    // message bubble), LinkedListView::event() finds its content extent no longer matches
    // m_llist's own size on a posted LayoutRequest/ContentsRectChange -- see that call site's
    // comment. Resize+compensate right there, in the same turn, so the intermediate
    // uncompensated relayout() is never painted (previously visible as a one-frame flicker of
    // the list growing/moving the wrong way before snapping back).
    //
    // Deliberately does NOT call viewportUpdated() itself -- see the REVERTED-connection comment
    // a few lines above this block: viewportUpdated()'s first action, keepCurrentConfiguration(),
    // is synchronous and would overwrite m_atEnd/m_atBegin/m_firstWidgetPos/m_lastWidgetEdge
    // before compensateSizeChange() (called from within resizeList() below) gets to read the
    // correct pre-growth snapshot. onListContentResized()'s own deferred handler still runs
    // right after this and refreshes that snapshot for the next change; its own resizeList()
    // call becomes a cheap no-op here since the size already matches.
    m_llist->setContentResizeHandler(
        [this]()
        {
            if (m_ignoreUpdates)
            {
                // Inside beginUpdate()/endUpdate() -- endUpdate()'s own resizeList("endUpdate")
                // owns resize+compensate for this batch; let LinkedListView fall back to its
                // plain relayout() for this specific event instead of racing that call.
                return;
            }
            resizeList("layoutRequest");
            onListContentResized();
        }
    );

    if (m_llist->frameWidth()!=0)
    {
        auto err=QString("CSS border, margin and padding for LinkedListView(FlyweightListView) must be 0 (actual: %1)").arg(m_llist->frameWidth());
        qCritical()<<err;

        //! @todo Support other frame widths using contentsRect()

        Q_ASSERT_X(m_llist->frameWidth()==0,"FlyweightListView",err.toStdString().data());
    }

    keepCurrentConfiguration();

    updateScrollBarOrientation();
    QObject::connect(m_vbar,&QScrollBar::valueChanged,[this](int value){m_vScrollCb(value);});
    QObject::connect(m_hbar,&QScrollBar::valueChanged,[this](int value){m_hScrollCb(value);});

    m_jumpEdge=new JumpEdge(m_view);
    m_jumpEdge->setDirection(m_stick);
    m_jumpEdge->setOrientation(m_llist->orientation());
    updateJumpEdgeVisibility();
    QObject::connect(
        m_jumpEdge,
        &JumpEdge::clicked,
        m_view,
        [this]()
        {
            onJumpEdgeClicked();
        }
    );

    updateListAlignment();
    QTimer::singleShot(0,m_obj,[this](){onResized();});
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::onFirstShow()
{
    if (m_firstShowDone)
    {
        return;
    }
    m_firstShowDone=true;

    // setupUi()'s own QTimer::singleShot(0,...) onResized() call above exists precisely because
    // m_obj can still have Qt's pre-layout default size when it is constructed, and that call
    // is what eventually corrects it -- one event loop turn later. A host that builds and shows
    // its whole widget tree in one synchronous pass (e.g. a window opening its initial content
    // from its own constructor, before its own show()) paints that one deferred turn as a
    // visible first-frame flash: the list area empty, then populated. Forcing m_obj's own
    // layout to activate synchronously right on first show -- instead of waiting for the
    // deferred call -- gives middleFrame/m_hbar/m_view their real geometry immediately; m_view
    // resizing in turn fires the QResizeEvent that the eventFilter() above forwards to
    // onViewportResized(), which is what actually populates/positions the list content. This is
    // additive, not a replacement: the deferred call above still runs normally and stays a
    // no-op once geometry has already settled here.
    if (m_obj->layout()!=nullptr)
    {
        m_obj->layout()->invalidate();
        m_obj->layout()->activate();
    }
    onResized();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::beginUpdate()
{
    if (fwlvDebugEnabled())
    {
        std::cerr << "CHAT-DEBUG " << printCurrentDateTime().toStdString()
                   << " beginUpdate()" << std::endl;
    }
    m_ignoreUpdates=true;

    // Snapshot for smooth following of appended items, see isSmoothAppendEligible()
    m_batchLiveInsert=false;
    m_batchBulk=false;
    m_batchPrevLastId.reset();
    m_smoothAnchorId.reset();
    if (m_smooth.enabled && m_stick==Direction::END)
    {
        if (const auto* last=lastItem())
        {
            m_batchPrevLastId=last->id();
        }
        // idle: an append leaves the last item where it is; animating: anchor on what is on screen
        captureSmoothAnchor(!m_smooth.active);
    }

    beginItemRangeChange();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::endUpdate()
{
#if 0
    qDebug() << printCurrentDateTime() << ": FlyweightListView_p::endUpdate()  " << m_obj;
#endif
    if (fwlvDebugEnabled())
    {
        std::cerr << "CHAT-DEBUG " << printCurrentDateTime().toStdString()
                   << " endUpdate() begin" << std::endl;
    }
    resizeList("endUpdate");
    m_ignoreUpdates=false;
    endItemRangeChange();
    viewportUpdated();

    m_batchLiveInsert=false;
    m_batchBulk=false;
    m_batchPrevLastId.reset();

    checkInvariants("endUpdate");
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::onListContentResized()
{
    // Shares m_resizeListTimer with configureWidget()'s widget-destroyed handler below --
    // both must do the same superset of work, since SingleShotTimer::shot() keeps only the
    // last-posted handler (see that call site's comment).
    m_resizeListTimer.shot(0,
        [this]()
        {
#if 0
            qDebug() << printCurrentDateTime() << ": FlyweightListView_p::onListContentResized() shot 0 " << m_obj;
#endif
            resizeList("onListContentResized");
            viewportUpdated();
        }
    );
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::configureWidget(const ItemT* item)
{
    auto mutableItem=const_cast<ItemT*>(item);
    auto widget=mutableItem->widget();

    PointerHolder::keepProperty(item,widget,ItemT::Property);
    QObject::disconnect(widget,nullptr,&m_qobjectHelper,nullptr);

    QObject::connect(widget,
                     &QObject::destroyed,
                     &m_qobjectHelper,
                     [this,id=item->id()]()
                     {
                        auto& idx=itemIdx();
                        idx.erase(id);

                        auto& order=itemOrder();
                        auto b=order.begin();
                        if (b!=order.end())
                        {
                            m_firstItem=&(*b);
                        }
                        else
                        {
                            m_firstItem=nullptr;
                        }
                        auto e=order.rbegin();
                        if (e!=order.rend())
                        {
                            m_lastItem=&(*e);
                        }
                        else
                        {
                            m_lastItem=nullptr;
                        }

                        // Same superset as onListContentResized()'s handler on this shared
                        // timer -- SingleShotTimer::shot() keeps only the LAST-posted handler
                        // (see its own doc comment), so whichever of the two wins the race must
                        // still do everything the other one would have done. This used to
                        // instead conditionally call endUpdate() based on m_ignoreUpdates
                        // *captured at subscribe time* (i.e. when the item was originally
                        // inserted, not when it was destroyed) -- stale by construction, and if
                        // it won the race against onListContentResized()'s handler,
                        // viewportUpdated() was skipped entirely: no checkItemCount(), no
                        // prefetch, no scrollbar/jump-edge refresh, so the view could sit short
                        // of items and never refill (the "gaps" variant of
                        // todo-chat-messages-missing-after-insert.md). viewportUpdated() itself
                        // already no-ops when m_ignoreUpdates is live-true (its own top-of-body
                        // check), so there is no need to re-check it here.
                        m_resizeListTimer.shot(0,
                                               [this]()
                                               {
                                                   resizeList("widget-destroyed");
                                                   viewportUpdated();
                                               }
                                            );
                     }
                );

    widget->removeEventFilter(&m_qobjectHelper);
    widget->installEventFilter(&m_qobjectHelper);

    if (m_insertItemCb)
    {
        m_insertItemCb(mutableItem);
    }
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
size_t FlyweightListView_p<ItemT,OrderComparer,IdComparer>::prefetchItemWindow() noexcept
{
    return autoPrefetchCount();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
size_t FlyweightListView_p<ItemT,OrderComparer,IdComparer>::autoPrefetchCount() noexcept
{
    m_prefetchItemWindow=std::max(m_prefetchItemWindow,static_cast<size_t>(qRound(visibleCount()*m_prefetchScreenCount)));
    return m_prefetchItemWindow;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
size_t FlyweightListView_p<ItemT,OrderComparer,IdComparer>::maxHiddenItemsBeyondEdge() noexcept
{
    return prefetchItemWindow()*m_maxHiddenRatio;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
size_t FlyweightListView_p<ItemT,OrderComparer,IdComparer>::prefetchThreshold() noexcept
{
    return prefetchItemWindow()*m_prefetchThresholdRatio;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
size_t FlyweightListView_p<ItemT,OrderComparer,IdComparer>::itemsCount() const noexcept
{
    return m_items.template get<1>().size();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
size_t FlyweightListView_p<ItemT,OrderComparer,IdComparer>::visibleCount() const noexcept
{
    size_t count=0;

    auto first=firstViewportItem();
    auto last=lastViewportItem();

#ifdef UISE_DESKTOP_FLYWEIGHTLISTVIEW_DEBUG
    qDebug() << printCurrentDateTime() << ": visibleCount() first="<<first<<" last="<<last;
#endif

    if (first&&last)
    {
        auto firstPos=m_llist->widgetSeqPos(first->widget());
        auto lastPos=m_llist->widgetSeqPos(last->widget());
        // Mirrors checkItemCount()'s own hiddenBefore/hiddenAfter underflow guard -- see its
        // comment. firstViewportItem()/lastViewportItem() are independent hit-tests (one has a
        // lastItem() fallback the other doesn't) that can disagree in direction if a widget is
        // unlinked/stale, and widgetSeqPos() returns 0 for a widget it doesn't recognise --
        // either way an unsigned lastPos-firstPos can wrap to ~2^64. That feeds straight into
        // the monotonically-non-decreasing m_prefetchItemWindow (autoPrefetchCount() below),
        // which only clear() ever resets -- one bad hit-test would otherwise poison it for the
        // rest of the view's life, silently disabling eviction and triggering endless prefetch.
        auto diff=static_cast<std::ptrdiff_t>(lastPos)-static_cast<std::ptrdiff_t>(firstPos);
        if (diff<0)
        {
            if (fwlvDebugEnabled())
            {
                std::cerr << "CHAT-FWLV-DEBUG: visibleCount() underflow guarded: firstPos="
                           << firstPos << " lastPos=" << lastPos << std::endl;
            }
            diff=-1;
        }
        count=static_cast<size_t>(diff)+1;
#ifdef UISE_DESKTOP_FLYWEIGHTLISTVIEW_DEBUG
        qDebug() << printCurrentDateTime() << ": visibleCount() firstPos="<<firstPos<<" lastPos="<<lastPos<<" count=" << count;
#endif
    }

    return count;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
bool FlyweightListView_p<ItemT,OrderComparer,IdComparer>::hasItem(const typename ItemT::IdType& id) const noexcept
{
    const auto& idx=itemIdx();
    auto it=idx.find(id);
    return it!=idx.end();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
const ItemT* FlyweightListView_p<ItemT,OrderComparer,IdComparer>::item(const typename ItemT::IdType &id) const noexcept
{
    const auto& idx=itemIdx();
    auto it=idx.find(id);
    return (it!=idx.end())?&(*it):nullptr;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
const auto& FlyweightListView_p<ItemT,OrderComparer,IdComparer>::itemOrder() const noexcept
{
    return m_items.template get<0>();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
auto& FlyweightListView_p<ItemT,OrderComparer,IdComparer>::itemOrder() noexcept
{
    return m_items.template get<0>();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
const auto& FlyweightListView_p<ItemT,OrderComparer,IdComparer>::itemIdx() const noexcept
{
    return m_items.template get<1>();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
auto& FlyweightListView_p<ItemT,OrderComparer,IdComparer>::itemIdx() noexcept
{
    return m_items.template get<1>();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
const ItemT* FlyweightListView_p<ItemT,OrderComparer,IdComparer>::firstItem() const noexcept
{
    const auto& order=itemOrder();
    auto it=order.begin();
    return (it!=order.end())?&(*it):nullptr;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
const ItemT* FlyweightListView_p<ItemT,OrderComparer,IdComparer>::lastItem() const noexcept
{
    const auto& order=itemOrder();
    auto it=order.rbegin();
    return it!=order.rend()?&(*it):nullptr;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
bool FlyweightListView_p<ItemT,OrderComparer,IdComparer>::isHorizontal() const noexcept
{
    return m_llist->orientation()==Qt::Horizontal;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::setFlyweightEnabled(bool enable) noexcept
{
    m_enableFlyweight=enable;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
bool FlyweightListView_p<ItemT,OrderComparer,IdComparer>::isFlyweightEnabled() const noexcept
{
    return m_enableFlyweight;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
QPoint FlyweightListView_p<ItemT,OrderComparer,IdComparer>::viewportBegin() const
{
    QPoint pos;

    switch (m_itemsAlignment)
    {
        case(FlyweightListViewAlignment::Center):
        {
            setOProp(pos,OProp::pos,oprop(m_llist,OProp::size,true)/2,true);
        }
        break;

        case(FlyweightListViewAlignment::Begin):
        {
            setOProp(pos,OProp::pos,0,true);
        }
        break;

        case(FlyweightListViewAlignment::End):
        {
            setOProp(pos,OProp::pos,oprop(m_llist,OProp::size,true) - 1,true);
        }
        break;
    }

    // Main-axis coordinate of the viewport's leading edge, in m_llist's OWN coordinate space
    // (itemAtPos() hit-tests m_llist). m_llist->pos() is how far the list has scrolled past its
    // own leading edge, normally <=0, so -pos lands inside the list. It is POSITIVE in exactly
    // one configuration: stick==END with content shorter than the viewport -- scrollTo()'s
    // minPos==maxPos==viewportSize-listSize branch, mirrored by onViewportResized()'s
    // `!(m_stick==END && listSize<viewSize)` guard -- where the whole list is parked flush
    // against the trailing edge with empty space before it. There the viewport's leading edge is
    // OUTSIDE the list, -pos goes negative, and QWidget::childAt() returns nullptr for an
    // out-of-bounds point, so firstViewportItem() was permanently null even though every item is
    // on screen (taking visibleCount(), keepCurrentConfiguration()'s anchor and
    // ChatMessagesView::firstViewportSortValue() down with it). Clamp to the list's own leading
    // edge: the first item in view is then the item at list coordinate 0, which is exactly what
    // the user sees at the top (left, when horizontal). Deliberately main-axis only -- the
    // transverse coordinate set by the alignment switch above is already list-local and correct.
    setOProp(pos,OProp::pos,std::max(-oprop(m_llist,OProp::pos),0));
    return pos;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
QPoint FlyweightListView_p<ItemT,OrderComparer,IdComparer>::listEndInViewport() const
{
    auto pos=m_llist->pos();
    auto propSize=oprop(m_llist,OProp::size);
    if (propSize>0)
    {
        setOProp(pos,OProp::pos,oprop(pos,OProp::pos)+propSize-1);
    }
    return pos;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
bool FlyweightListView_p<ItemT,OrderComparer,IdComparer>::isAtBegin() const
{
    // todo-chat-first-live-message-not-shown-in-empty-chat.md: an empty list is trivially at
    // both edges -- checked first because a stick==END empty list is NOT at pos==0 (see isAtEnd()
    // below for why), which used to make this false too despite there being nothing to scroll to.
    if (itemsCount()==0)
    {
        return true;
    }
    return oprop(m_llist->pos(),OProp::pos)==0;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
bool FlyweightListView_p<ItemT,OrderComparer,IdComparer>::isAtEnd() const
{
    // todo-chat-first-live-message-not-shown-in-empty-chat.md: for a stick==END list, scrollTo()
    // parks a zero-size list at pos==viewportSize (its minPos==maxPos==viewportSize-listSize
    // branch with listSize==0), one pixel past what listEndInViewport() would compute for any
    // non-empty list (it only applies the trailing "-1" when propSize>0). That made isAtEnd()
    // false for a brand-new, still-empty chat page -- so keepCurrentConfiguration() recorded
    // m_atEnd=false, and the first message inserted afterwards (resizeList() growing the list
    // 0->H) took compensateSizeChange()'s anchor branch instead of its at-edge scrollToEdge()
    // branch. With no anchor to find (the list was empty a moment ago), that branch left the
    // list sitting below the viewport with nothing compensated -- the bubble was inserted and
    // indexed (mark-read, scrolling and reopening the page all proved it was there) but never
    // scrolled into view. An empty list has nothing to scroll past, so it counts as at both
    // edges unconditionally, same as clear() already sets m_atBegin=m_atEnd=true.
    if (itemsCount()==0)
    {
        return true;
    }
    return oprop(listEndInViewport(),OProp::pos)<=(oprop(m_view,OProp::size)-1);
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
int FlyweightListView_p<ItemT,OrderComparer,IdComparer>::endItemEdge() const
{
    return oprop(m_llist,OProp::edge);
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::updateStickingPositions()
{
    if (m_smooth.active)
    {
        // The animation owns the position until it finishes, and finishSmoothFollow() lands exactly
        // on the edge. Snapping to it here would end the animation at once.
        return;
    }

    auto begin=oprop(m_llist->pos(),OProp::pos);
    auto end=oprop(listEndInViewport(),OProp::pos);
    auto viewPortSize=oprop(m_view,OProp::size);

#if 0
    qDebug() << printCurrentDateTime() << ": FlyweightListView_p::updateStickingPositions() " << m_obj
                       << " begin="<<begin << " end="<<end << " viewPortSize="<<viewPortSize;
#endif

    if (begin>0)
    {
        if (fwlvDebugEnabled())
        {
            std::cerr << "CHAT-FWLV-DEBUG: updateStickingPositions() begin=" << begin
                       << ">0 -> scrollToEdge(HOME), overriding whatever compensateSizeChange() "
                          "just set (m_stick=" << static_cast<int>(m_stick) << ")" << std::endl;
        }
        scrollToEdge(Direction::HOME);
    }
    else if (end<(viewPortSize-1))
    {
        if (fwlvDebugEnabled())
        {
            std::cerr << "CHAT-FWLV-DEBUG: updateStickingPositions() end=" << end << " < "
                          "viewPortSize-1=" << (viewPortSize-1) << " -> scrollToEdge(END), "
                          "overriding whatever compensateSizeChange() just set (m_stick="
                       << static_cast<int>(m_stick) << ")" << std::endl;
        }
        scrollToEdge(Direction::END);
    }
    else if (fwlvDebugEnabled())
    {
        std::cerr << "CHAT-FWLV-DEBUG: updateStickingPositions() begin=" << begin << " end="
                   << end << " viewPortSize=" << viewPortSize << " -- no edge snap" << std::endl;
    }
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::onResized()
{
    auto margins=m_obj->contentsMargins();
    m_hbarHolder->resize(m_obj->width()-m_vbarHolder->width()-margins.left()-margins.right(),m_hbarHolder->height());
    updateJumpEdgePosition();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::onViewportResized(QResizeEvent *event)
{
    if (fwlvDebugEnabled())
    {
        std::cerr << "CHAT-DEBUG " << printCurrentDateTime().toStdString()
                   << " onViewportResized() oldSize=" << event->oldSize().height()
                   << " newSize=" << event->size().height()
                   << " m_llist.pos=" << m_llist->pos().y()
                   << std::endl;
    }

    m_viewSize=event->oldSize();
    if (!m_viewSize.isValid())
    {
        m_viewSize=QSize(0,0);
    }

    bool moveList=false;
    QPoint movePos=m_llist->pos();

    // check if list must be moved
    auto oldViewSize=oprop(m_viewSize,OProp::size);
    auto viewSize=oprop(m_view,OProp::size);
    auto edge=endItemEdge();
    bool moveEnd=edge==(oldViewSize-1)
            ||
            ((edge>(viewSize-1)) && (viewSize<oldViewSize))
            ||
            ((edge<(viewSize-1)) && (viewSize>oldViewSize))
    ;
    bool moveBegin=(edge<(viewSize-1)) && (viewSize>oldViewSize);

    // if size of viewport changed then list will try to fit the viewport as much as possible
    // While smooth following the list is deliberately offset from the edge it sticks to, so it must
    // not be moved to fit the new size; the offset is clamped below instead.
    if (!m_smooth.active && ((m_stick==Direction::HOME && moveBegin) || (m_stick==Direction::END && moveEnd)))
    {
        auto delta=viewSize-oldViewSize;
        auto newPos=oprop(m_llist,OProp::pos)+delta;
        auto listSize=oprop(m_llist,OProp::size);
        if ((newPos+listSize)<0)
        {
            newPos=0;
            if (m_stick==Direction::END)
            {
                newPos=viewSize-listSize;
            }
        }
        if (newPos>0
            &&
            !(m_stick==Direction::END && listSize<viewSize)
            )
        {
            newPos=0;
        }
        setOProp(movePos,OProp::pos,newPos);
        moveList=true;
    }

#if 0

    qDebug() << printCurrentDateTime() << ": FlyweightListView_p::onViewportResized() " << m_obj << " old m_viewSize=" << m_viewSize << " movePos="<<movePos << " moveEnd="<<moveEnd<<" moveBegin="<<moveBegin << " moveList="<<moveList;

#endif

    if (moveList)
    {
        if (fwlvDebugEnabled())
        {
            std::cerr << "CHAT-DEBUG " << printCurrentDateTime().toStdString()
                       << " onViewportResized() moving m_llist to y=" << movePos.y()
                       << std::endl;
        }
        m_llist->move(movePos);
    }

    // update page step
    updatePageStep();

    // resize only that dimension of the list that doesn't match the orientation
    auto otherSize=listOtherSize(oprop(event->size(),OProp::size,true),oprop(m_llist->sizeHint(),OProp::size,true));
    QSize newListSize;
    setOProp(newListSize,OProp::size,oprop(m_llist,OProp::size));
    setOProp(newListSize,OProp::size,otherSize,true);
    m_llist->resize(newListSize);

    // if the view widened (or the list's other-axis size shrank) past the list's stale other-axis
    // position, snap the list back -- see clampOtherAxisPos() for why nothing else does this
    clampOtherAxisPos();

    if (m_smooth.active)
    {
        // the target moved with the viewport size: keep the offset in [0,max] or finish
        clampSmoothLag();
    }

    // process updated viewport
    viewportUpdated();

    // update stick positions
    if (fwlvDebugEnabled())
    {
        std::cerr << "CHAT-DEBUG " << printCurrentDateTime().toStdString()
                   << " onViewportResized() scheduling updateStickingPositions() 0ms"
                   << std::endl;
    }
    m_updateStickingPositionsTimer.shot(
        0,
        [this]()
        {
            if (fwlvDebugEnabled())
            {
                std::cerr << "CHAT-DEBUG " << printCurrentDateTime().toStdString()
                           << " updateStickingPositions() firing (from onViewportResized)"
                           << std::endl;
            }
            updateStickingPositions();
        }
    );
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::compensateSizeChange()
{
    if (m_stick==Direction::END && (m_smooth.active || isSmoothAppendEligible()) && compensateSmoothFollow())
    {
        return;
    }

    if ((m_atEnd && m_stick==Direction::END ) || (m_atBegin && m_stick==Direction::HOME)
        || (m_atFollowLimit && m_stick==Direction::END))
    {
        if (fwlvDebugEnabled())
        {
            std::cerr << "CHAT-FWLV-DEBUG: compensateSizeChange() at-edge branch, m_stick="
                       << static_cast<int>(m_stick) << " llist.pos=" << oprop(m_llist->pos(),OProp::pos)
                       << " -> scrollToEdge" << std::endl;
        }
        // Honours the follow limit (a plain scrollToEdge() when none is set).
        followStickEdge();
        return;
    }

    // Not flush at the sticking edge: anchor the viewport to whichever end it sticks to, so an
    // in-place size change elsewhere shifts content away from that anchor instead of past it.
    //   - m_stick==END (chat): anchor the LAST viewport item's bottom edge. A change above it
    //     (including inside it, e.g. a reaction chip growing that same bubble) shifts the list
    //     up, extending the grown item upward with everything at/below the anchor unmoved. A
    //     change below the last viewport item (below the viewport) leaves the anchor unmoved,
    //     so nothing is compensated -- correct, since the visible content didn't change.
    //   - otherwise (HOME): the pre-existing behaviour, anchored on the FIRST viewport item's
    //     top position -- a change pushes content below it down.
    bool stickEnd=(m_stick==Direction::END);

    const ItemT* oldItem=nullptr;

    const auto& idx=itemIdx();
    const auto& order=itemOrder();
    const auto& anchorId=stickEnd?m_lastViewportItemID:m_firstViewportItemID;
    const auto& anchorSortValue=stickEnd?m_lastViewportSortValue:m_firstViewportSortValue;
    if (auto it=idx.find(anchorId); it!=idx.end())
    {
        oldItem=&(*it);
    }
    else if (auto it=order.find(anchorSortValue); it!=order.end())
    {
        oldItem=&(*it);
    }
    else if (stickEnd)
    {
        // Mirror of the HOME-branch scan below, walking from the tail: the LAST item whose sort
        // value is still <= the remembered one, i.e. the nearest surviving neighbour on the
        // correct side if the exact anchor item itself was removed.
        for (auto it=order.rbegin();it!=order.rend();++it)
        {
            if (m_orderComparer(it->sortValue(),anchorSortValue) || itemOrdersEqual(it->sortValue(),anchorSortValue))
            {
                oldItem=&(*it);
                break;
            }
        }
    }
    else
    {
        for (auto it=order.begin();it!=order.end();++it)
        {
            if (m_orderComparer(anchorSortValue,it->sortValue()) || itemOrdersEqual(anchorSortValue,it->sortValue()))
            {
                oldItem=&(*it);
                break;
            }
        }
    }
    if (!oldItem)
    {
        if (fwlvDebugEnabled())
        {
            // ItemT::IdType is generic (not necessarily std::ostream-streamable, e.g. ObjectId
            // in the whitemdesktop chat instantiation only has toString()) -- not printed here.
            std::cerr << "CHAT-FWLV-DEBUG: compensateSizeChange() anchor item not found at all "
                          "(neither by id, by sort value, nor by linear scan) -- no compensation "
                          "applied" << std::endl;
        }
        return;
    }
    auto oldWidget=oldItem->widget();
    if (!oldWidget)
    {
        if (fwlvDebugEnabled())
        {
            std::cerr << "CHAT-FWLV-DEBUG: compensateSizeChange() anchor item found but has a "
                          "null widget -- no compensation applied" << std::endl;
        }
        return;
    }

    auto anchorProp=stickEnd?OProp::edge:OProp::pos;
    auto rememberedPos=stickEnd?m_lastWidgetEdge:m_firstWidgetPos;
    auto oldWidgetPos=oprop(oldWidget,anchorProp);
    if (oldWidgetPos!=rememberedPos)
    {
        auto delta=rememberedPos-oldWidgetPos;
        auto pos=m_llist->pos();
        auto oldListPos=oprop(pos,OProp::pos);
        setOProp(pos,OProp::pos,oprop(pos,OProp::pos)+delta);
        if (fwlvDebugEnabled())
        {
            std::cerr << "CHAT-FWLV-DEBUG: compensateSizeChange() anchor-based (" << (stickEnd?"end":"home")
                       << "): rememberedPos=" << rememberedPos << " currentPos=" << oldWidgetPos
                       << " delta=" << delta << " llist.pos " << oldListPos << " -> "
                       << oprop(pos,OProp::pos) << std::endl;
        }
        m_llist->move(pos);
    }
    else if (fwlvDebugEnabled())
    {
        std::cerr << "CHAT-FWLV-DEBUG: compensateSizeChange() anchor-based (" << (stickEnd?"end":"home")
                   << "): no change, anchor already at remembered pos " << rememberedPos << std::endl;
    }

    if (fwlvDebugEnabled())
    {
        std::cerr << "CHAT-DEBUG " << printCurrentDateTime().toStdString()
                   << " compensateSizeChange() scheduling updateStickingPositions() 0ms"
                   << std::endl;
    }
    m_updateStickingPositionsTimer.shot(
        0,
        [this]()
        {
            if (fwlvDebugEnabled())
            {
                std::cerr << "CHAT-DEBUG " << printCurrentDateTime().toStdString()
                           << " updateStickingPositions() firing (from compensateSizeChange)"
                           << std::endl;
            }
            updateStickingPositions();
        }
    );
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::updateScrollBarOrientation()
{
    if (isHorizontal())
    {
        m_hScrollCb=[this](int value){onMainSbarChanged(value);};
        m_vScrollCb=[this](int value){onOtherSbarChanged(value);};

        m_vbar->setSingleStep(1);
        m_vbar->setPageStep(FlyweightListView<ItemT>::DefaultPageStep);

        m_hbar->setSingleStep(m_singleStep);
        m_hbar->setPageStep(m_pageStep);
    }
    else
    {
        m_vScrollCb=[this](int value){onMainSbarChanged(value);};
        m_hScrollCb=[this](int value){onOtherSbarChanged(value);};

        m_vbar->setSingleStep(m_singleStep);
        m_vbar->setPageStep(m_pageStep);

        m_hbar->setSingleStep(1);
        m_hbar->setPageStep(FlyweightListView<ItemT>::DefaultPageStep);
    }
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::setOrientation(Qt::Orientation orientation)
{
    beginUpdate();
    clear();
    m_llist->setOrientation(orientation);
    updateScrollBarOrientation();
    updatePageStep();
    m_jumpEdge->setOrientation(orientation);
    endUpdate();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::updatePageStep()
{
    m_pageStep=std::max(
                static_cast<size_t>(oprop(m_view,OProp::size)),
                m_minPageStep
                );
    if (isHorizontal())
    {
        m_hbar->setPageStep(m_pageStep);
        m_vbar->setPageStep(FlyweightListView<ItemT>::DefaultPageStep);
    }
    else
    {
        m_hbar->setPageStep(FlyweightListView<ItemT>::DefaultPageStep);
        m_vbar->setPageStep(m_pageStep);
    }
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::viewportUpdated()
{
#if 0
    qDebug() << printCurrentDateTime() << ": FlyweightListView_p::viewportUpdated()  " << m_obj << " m_ignoreUpdates="<<m_ignoreUpdates;
#endif
    if (m_ignoreUpdates)
    {
        return;
    }

    informViewportUpdated();

    m_checkItemCountTimer.shot(
        10,
        [this]()
        {
            checkItemCount();
        }
    );

    applyScrollBarsTransitionNow();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::informViewportUpdated()
{
#if 0
    qDebug() << printCurrentDateTime() << ": FlyweightListView_p::informViewportUpdated()  " << m_obj;
#endif

    auto l_firstViewportItemID=m_firstViewportItemID;
    auto l_firstViewportSortValue=m_firstViewportSortValue;
    auto l_lastViewportItemID=m_lastViewportItemID;
    auto l_lastViewportSortValue=m_lastViewportSortValue;
    auto l_cleared=m_cleared;
    m_cleared=false;

    // Captured before keepCurrentConfiguration() overwrites m_listSize, so these are the
    // geometry as of the PREVIOUS call -- m_llist's own position isn't touched by
    // keepCurrentConfiguration() itself (the scroll already happened in scrollTo(), before
    // viewportUpdated()/this method run), so without this the comparison below would always be
    // against stale (already-current) values.
    auto l_listPos=m_lastInformedListPos;
    auto l_listSize=oprop(m_listSize,OProp::size);

    keepCurrentConfiguration();

    m_scrollBarsTimer.shot(10,[this](){updateScrollBars();});

    auto curListPos=oprop(m_llist->pos(),OProp::pos);
    auto curListSize=oprop(m_listSize,OProp::size);
    m_lastInformedListPos=curListPos;

    //! @todo Use ID comparer for comparing od ids
    bool boundaryChanged=
            l_cleared ||
            l_firstViewportItemID!=m_firstViewportItemID ||
            !itemOrdersEqual(l_firstViewportSortValue,m_firstViewportSortValue) ||
            l_lastViewportItemID!=m_lastViewportItemID ||
            !itemOrdersEqual(l_lastViewportSortValue,m_lastViewportSortValue);

    // Scrolling within a single item taller than the viewport changes neither boundary item, so
    // boundaryChanged alone used to leave updateJumpEdgeVisibility() permanently stale for that
    // case -- widen the trigger to any actual scroll/resize, while still gating the (heavier,
    // prefetch-driving) m_viewportChangedCb strictly on boundaryChanged, matching its original
    // contract.
    bool geometryChanged=l_listPos!=curListPos || l_listSize!=curListSize;

    if (boundaryChanged)
    {
        m_pendingViewportChangedInform=true;
    }

    if (boundaryChanged || geometryChanged)
    {
#if 0
        qDebug() << printCurrentDateTime() << ": FlyweightListView_p::informViewportUpdated()  " << m_obj << " inform";
#endif
        m_informViewportUpdateTimer.shot(0,
            [this]()
            {
                updateJumpEdgeVisibility();
                if (m_pendingViewportChangedInform)
                {
                    m_pendingViewportChangedInform=false;
                    if (m_viewportChangedCb)
                    {
                        m_viewportChangedCb(item(m_firstViewportItemID),item(m_lastViewportItemID));
                    }
                }
            }
        );
    }
    else
    {
#if 0
        qDebug() << printCurrentDateTime() << ": FlyweightListView_p::informViewportUpdated()  " << m_obj << " skip";
#endif
    }
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
bool FlyweightListView_p<ItemT,OrderComparer,IdComparer>::isStructurallyConsistent() const
{
    // every indexed item must be reachable from the head of the linked list; one more than the
    // index is walked so that a list longer than the index is caught too
    const auto count=itemsCount();
    if (m_llist->reachableCount(count+1)!=count)
    {
        return false;
    }

    // same as check 2 of checkInvariants(): a zero size means "not sized yet", not "undersized"
    auto currentMain=oprop(m_llist->size(),OProp::size);
    auto hintMain=oprop(m_llist->sizeHint(),OProp::size);
    if (currentMain>0 && currentMain<hintMain)
    {
        return false;
    }

    return true;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::checkInvariants(const char* op) const
{
    if (!fwlvDebugEnabled())
    {
        return;
    }

    const auto& order=itemOrder();

    // 1) every item in the sort-order index must still be a live member of the linked list.
    size_t orderCount=0;
    for (auto it=order.begin();it!=order.end();++it)
    {
        ++orderCount;
        auto widget=it->widget();
        if (widget==nullptr)
        {
            std::cerr << "CHAT-FWLV-DEBUG[" << op << "]: item at order pos " << (orderCount-1)
                       << " has a null widget" << std::endl;
            continue;
        }
        if (!m_llist->containsWidget(widget))
        {
            std::cerr << "CHAT-FWLV-DEBUG[" << op << "]: item at order pos " << (orderCount-1)
                       << " widget=" << static_cast<const void*>(widget)
                       << " is orphaned from the linked list" << std::endl;
        }
    }

    // 2) m_llist must never be smaller (main axis) than its own sizeHint(). relayout() has no
    // bound against placing items past the widget's current rect -- if resizeList() hasn't
    // caught up to the true content size yet (e.g. adjustCurrentMessagesList() toggling
    // separator visibility on other items between an insert's own synchronous relayout() and
    // endUpdate()'s resizeList() call), trailing items are positioned past m_llist's
    // bottom/right edge and silently clipped by Qt: still fully "loaded" (present in the index,
    // linked into m_llist, isVisible()==true) but never actually drawn. Checks 1/3 above/below
    // only look at membership and order, not size, so this is the one gap they can't see -- see
    // todo-chat-messages-missing-after-insert.md.
    {
        auto currentMain=oprop(m_llist->size(),OProp::size);
        auto hintMain=oprop(m_llist->sizeHint(),OProp::size);
        // currentMain>0: a zero-size list is "not sized yet", not "undersized" -- endUpdate()'s
        // own resizeList() call is about to give it its first real size. insertContinuousItems()
        // runs its check before that, so without this guard every batch load reports a false
        // positive (observed: "size 0 is smaller than its own sizeHint() 424" on chat open).
        if (currentMain>0 && currentMain<hintMain)
        {
            std::cerr << "CHAT-FWLV-DEBUG[" << op << "]: m_llist main-axis size " << currentMain
                       << " is smaller than its own sizeHint() " << hintMain
                       << " -- trailing items may be clipped past its edge" << std::endl;
        }
    }

    // 3) walking the linked list front-to-back must visit the same n widgets, in the same
    // order, as iterating the sort-order index. widgetAtSeqPos() is O(pos) per call, so this
    // is O(n^2); only ever runs under the debug env var. The probe is capped well beyond the
    // expected length as a defensive bound in case the two have diverged in a way that would
    // otherwise make this loop unbounded.
    std::vector<QWidget*> llWidgets;
    size_t maxProbe=orderCount+64;
    for (size_t pos=0; pos<maxProbe; ++pos)
    {
        auto w=m_llist->widgetAtSeqPos(pos);
        if (w==nullptr)
        {
            break;
        }
        llWidgets.push_back(w);
    }

    if (llWidgets.size()!=orderCount)
    {
        std::cerr << "CHAT-FWLV-DEBUG[" << op << "]: linked-list length " << llWidgets.size()
                   << " != sort-order length " << orderCount
                   << " -- an item is orphaned from head (unreachable via next()) or the linked "
                      "list holds a widget the sort-order index does not know about"
                   << std::endl;
        return;
    }

    size_t i=0;
    for (auto it=order.begin();it!=order.end();++it,++i)
    {
        if (it->widget()!=llWidgets[i])
        {
            std::cerr << "CHAT-FWLV-DEBUG[" << op << "]: order/linked-list order mismatch at "
                          "pos " << i << std::endl;
            break;
        }
    }

    // 4) two widgets actually linked into m_llist must never overlap on the main axis -- this is
    // the geometry-level symptom of check 3's structural orphaning (an item unlinked from head
    // keeps its old, now-stale geometry while relayout() repacks the reachable chain over it) and
    // would also catch a future defect that leaves the chain structurally intact but mispositions
    // a widget. Skipped for hidden/empty items -- relayout() itself skips them and never touches
    // their geometry (see LinkedListView_p::isEmptyItem()).
    {
        int prevEdge=std::numeric_limits<int>::min();
        bool havePrev=false;
        for (auto w : llWidgets)
        {
            if (w==nullptr || (w->isHidden() && !w->sizePolicy().retainSizeWhenHidden()))
            {
                continue;
            }
            auto begin=oprop(w->geometry(),OProp::pos);
            auto end=oprop(w->geometry(),OProp::edge);
            if (havePrev && begin<=prevEdge)
            {
                std::cerr << "CHAT-FWLV-DEBUG[" << op << "]: widget=" << static_cast<const void*>(w)
                           << " main-axis range starts at " << begin
                           << " which overlaps the previous widget's edge at " << prevEdge
                           << std::endl;
            }
            prevEdge=end;
            havePrev=true;
        }
    }
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
QWidget* FlyweightListView_p<ItemT,OrderComparer,IdComparer>::insertItemToContainer(const ItemT& item, bool findAfterWidget)
{
    auto& idx=itemIdx();
    auto result=idx.insert(item);
    if (!result.second)
    {
        if (result.first->widget()!=item.widget())
        {
            removeItem(result.first->id());
            result=idx.insert(item);
            Q_ASSERT(result.second);
            configureWidget(&(*result.first));
        }
        else
        {
            // FlyweightListItem::sortValue() reads the sort key *live* from the wrapped, mutable
            // object rather than a value copied in at insertion time -- this no-op modify() is
            // here so boost knows the ordered_non_unique index's key *might* have changed and
            // should be re-checked/re-positioned. This IS a live path that mutates a
            // still-inserted item's sort value: reorderItem() is called for exactly this reason
            // (the chat list swaps its row's live sort key -- see ChatListItem::fill() -- then
            // asks the view to reorder that same still-inserted item), so this modify() call is
            // load-bearing, not defensive. The other item-mutation path stays excluded as before:
            // ChatMessages::inPlaceUpdateFields() deliberately refuses any change to
            // chat_msg::sort_oid, so a message resend (commitResend() in
            // whitemclient/chat/resendmessage.cpp, which DOES re-stamp sort_oid) always lands on
            // the dedup remove+reinsert branch above instead of here. Any future path that
            // changes an item's sort value while it is live in this index must pair the mutation
            // with a call that reaches this modify() (insertItem()/reorderItem()), or the ordered
            // index silently corrupts (boost's contract: keys must not change without notifying
            // the index).
            idx.modify(result.first,[](auto&){});
        }
    }
    else
    {
        configureWidget(&(*result.first));
    }

    QWidget* afterWidget=nullptr;
    if (findAfterWidget)
    {
        const auto& order=itemOrder();
        auto it=m_items.template project<0>(result.first);
        if (it!=order.begin())
        {
            --it;
            afterWidget=it->widget();
        }
    }

    // The batch path (insertContinuousItems()) is protected against a stale anchor by
    // LinkedListView_p::insertWidgets()'s own tail-append fallback (triggered when the anchor's
    // LinkedListViewItem property is gone) -- but that fallback is reached only downstream, by
    // accident of what insertWidgets() happens to catch. This single-item path -- used for
    // every dedup remove+reinsert (an already-displayed id whose widget changed) and every live
    // arrival -- had no equivalent check of its own before handing the anchor off.
    // containsWidget() exists specifically to validate an anchor (added for the batch-path fix)
    // but until now was only ever called from the debug-only checkInvariants(). Validate here
    // too: an anchor insertWidgetAfter() can't actually find is worse than no anchor at all --
    // falling back to nullptr (insertWidgetAfter()'s own "no anchor" branch resolves to
    // inserting before head) is always safe, whereas handing over a stale pointer risks
    // whatever insertWidgets() does when its own downstream checks don't happen to catch it.
    if (afterWidget!=nullptr && !m_llist->containsWidget(afterWidget))
    {
        if (fwlvDebugEnabled())
        {
            std::cerr << "CHAT-FWLV-DEBUG: insertItemToContainer() anchor widget is not (or no "
                         "longer) part of the linked list, falling back to no anchor" << std::endl;
        }
        afterWidget=nullptr;
    }

    return afterWidget;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::insertItem(const ItemT& item, bool adjustMinMax)
{
    if (adjustMinMax)
    {
        if (!m_minSortValueSet || m_orderComparer(item.sortValue(),m_minSortValue))
        {
            m_minSortValue=item.sortValue();
            m_minSortValueSet=true;
        }
        if (!m_maxSortValueSet || m_orderComparer(m_maxSortValue,item.sortValue()))
        {
            m_maxSortValue=item.sortValue();
            m_maxSortValueSet=true;
        }
    }

    m_llist->insertWidgetAfter(item.widget(),insertItemToContainer(item));
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::reorderItem(const ItemT& item, bool adjustMinMax)
{
    // This is the path an item's sort value is mutated *live*, in place, while still a member of
    // this view's boost::multi_index container -- the chat list (ChatListItem::fill() swaps
    // m_chat, which doubles as the row's sort key, then ChatList::onChatReorderRequested() calls
    // this) is the confirmed real caller. It used to be believed unreachable; it is not, and that
    // belief is why the two defects below went unnoticed:
    //
    //  1) firstItem()/lastItem() used to be read BEFORE the item's new position was applied to
    //     the ordered index (insertItemToContainer()'s idx.modify() call), so the edge tests
    //     compared item.sortValue() -- always read *live*, see FlyweightListItem::sortValue() --
    //     against whatever structurally sat at begin()/rbegin() at that moment. That is only a
    //     genuinely different node when some OTHER item occupies the edge; when item ITSELF was
    //     already the structural edge (still true at that point, since it hadn't been
    //     repositioned yet), the "comparison" quietly became item.sortValue() against itself,
    //     always false, and the branch never fired -- accidental, not a deliberate exemption.
    //  2) both edge branches unconditionally removeItem() the row whenever the view wasn't
    //     sticking to that edge -- silently deleting it, with no callback and no refetch. Because
    //     of (1), this only ever fired when the item was NEWLY arriving at an edge from somewhere
    //     else -- exactly the "chat jumps to the top of a HOME-sticking chat list while the view
    //     isn't scrolled to the very top" case -- which is a real, common reorder, not an
    //     out-of-window case that should be silently dropped.
    //
    // Fix: capture edge identity (not value) both BEFORE and AFTER repositioning the item in the
    // container. "Was/now is exactly firstItem()/lastItem()" is well-defined regardless of the
    // live-value staleness that made comparing sortValue()s unreliable above, and reproduces (1)'s
    // accidental-but-correct "already at this edge, stays there" case deliberately instead of by
    // accident, while replacing (2)'s "arriving at an edge" test with the same identity check so
    // it only fires for an item that is genuinely, newly the extreme -- never for one merely
    // moving around inside the already-loaded window.
    //
    //  3) Identity alone is not enough to decide to DROP a row that newly becomes the first/last one.
    //     Dropping is only right when there may be unfetched rows between the loaded window's edge
    //     and the item's new position -- checkItemCount() then re-fetches it in place via
    //     canFetchBefore/canFetchAfter. When the loaded window already reaches the edge of the data
    //     (the owner pinned the marker there: !canFetchBefore/!canFetchAfter) there is no gap, nothing
    //     would ever fetch the row back, and dropping it just loses it until the view is reloaded --
    //     that is how a chat whose last message was deleted (its sort key moves back, to the bottom
    //     of a fully loaded chat list) used to vanish. So in that case keep the row and extend the
    //     marker to it. Only an already-set marker is ever extended: creating one would falsely close
    //     an open edge and stop the prefetch.
    //
    //     "Edge loaded" is exactly the negation of checkItemCount()'s canFetchBefore/canFetchAfter and
    //     must stay in lockstep with it. It is evaluated HERE, against the markers as the owner left
    //     them: the adjustMinMax block below moves a marker onto the item's own new value, after which
    //     the marker no longer says whether the window ever reached the previous edge of the data.
    const auto* prevFirst=firstItem();
    const auto* prevLast=lastItem();
    const bool wasFirst=(prevFirst==&item);
    const bool wasLast=(prevLast==&item);
    const bool endLoaded=m_maxSortValueSet && prevLast!=nullptr &&
                           !m_orderComparer(prevLast->sortValue(),m_maxSortValue);
    const bool beginLoaded=isBeginLoadedAt(prevFirst);

    if (adjustMinMax)
    {
        if (!m_minSortValueSet || m_orderComparer(item.sortValue(),m_minSortValue))
        {
            m_minSortValue=item.sortValue();
            m_minSortValueSet=true;
        }
        if (!m_maxSortValueSet || m_orderComparer(m_maxSortValue,item.sortValue()))
        {
            m_maxSortValue=item.sortValue();
            m_maxSortValueSet=true;
        }
    }

    auto afterWidget=insertItemToContainer(item,true);

    const bool isLast=(lastItem()==&item);
    if (isLast && !wasLast && !(m_stick==Direction::END && (isAtEnd() || m_smooth.active)))
    {
        if (!endLoaded)
        {
            removeItem(item.id());
            return;
        }
        if (m_orderComparer(m_maxSortValue,item.sortValue()))
        {
            m_maxSortValue=item.sortValue();
        }
    }

    const bool isFirst=(firstItem()==&item);
    if (isFirst && !wasFirst && !(m_stick==Direction::HOME && isAtBegin()))
    {
        if (!beginLoaded)
        {
            removeItem(item.id());
            return;
        }
        if (m_orderComparer(item.sortValue(),m_minSortValue))
        {
            m_minSortValue=item.sortValue();
        }
    }

    m_llist->insertWidgetAfter(item.widget(),afterWidget);

    checkInvariants("reorderItem");
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::insertContinuousItems(const std::vector<ItemT>& items)
{
    if (items.empty())
    {
        return;
    }

    // fetched/loaded content, not a live append: never animated
    m_batchBulk=true;

    // One item per id, the last one wins, as if the items were inserted one by one. A batch that
    // names an id twice must not reach the passes below: the second copy replaces the first one in
    // the container, which drops its widget, and the fallback pass at the bottom would then insert
    // that dropped widget again. It is deleted on the next turn of the event loop without
    // m_removeItemCb, so whoever tracks the items by the callbacks is left with a dangling pointer.
    std::vector<bool> superseded(items.size(),false);
    {
        const auto& idIdx=itemIdx();
        std::set<std::decay_t<decltype(items.front().id())>,IdComparer> ids(idIdx.key_comp());
        for (size_t i=items.size();i-->0;)
        {
            superseded[i]=!ids.insert(items[i].id()).second;
        }
    }
    std::vector<ItemT> batch;
    batch.reserve(items.size());
    for (size_t i=0;i<items.size();++i)
    {
        if (!superseded[i])
        {
            batch.push_back(items[i]);
        }
    }
    for (size_t i=0;i<items.size();++i)
    {
        if (!superseded[i])
        {
            continue;
        }
        auto* widget=items[i].widget();
        const bool kept=std::any_of(batch.begin(),batch.end(),[widget](const ItemT& item){return item.widget()==widget;});
        // A widget that is already in the view is left there: inserting the winner removes it the usual way.
        const auto& idIdx=itemIdx();
        const auto current=idIdx.find(items[i].id());
        if (!kept && (current==idIdx.end() || current->widget()!=widget))
        {
            ItemT::dropWidget(widget);
        }
    }

    // Insert every item into the sort-order/id container first, WITHOUT asking
    // insertItemToContainer() for an anchor widget yet (findAfterWidget=false). Computing the
    // anchor up front, at i==0, as this used to, is unsafe: a *later* iteration's dedup-by-id
    // branch (see insertItemToContainer() above) can removeItem() an existing entry -- and
    // that entry can be the very widget just captured as the anchor -- leaving
    // insertWidgetsAfter() a dangling/orphaned pointer (the "insertWidgets() silently orphans
    // the entire list" defect). Look the anchor up once, after every container mutation this
    // batch will make is already done.
    std::vector<QWidget*> widgets;
    widgets.reserve(batch.size());
    for (const auto& item : batch)
    {
        insertItemToContainer(item,false);
        widgets.push_back(item.widget());
    }

    const auto& idx=itemIdx();
    const auto& order=itemOrder();

    QWidget* afterWidget=nullptr;
    bool contiguous=false;
    auto frontIdxIt=idx.find(batch.front().id());
    if (frontIdxIt!=idx.end())
    {
        auto orderIt=m_items.template project<0>(frontIdxIt);
        if (orderIt!=order.begin())
        {
            auto beforeIt=orderIt;
            --beforeIt;
            afterWidget=beforeIt->widget();
        }

        // Verify the batch really is contiguous in the final sort order -- "items must be
        // pre-sorted" (documented on the public overload) doesn't imply "contiguous with
        // what's already loaded"; ChatMessagesView::insertFetched()'s incremental branch, for
        // instance, hands whatever range the server returned. insertWidgetsAfter() places the
        // whole batch as one contiguous run after a single anchor -- if some other,
        // already-loaded item actually belongs between two entries of this batch, that
        // placement would silently diverge from sort order, which is exactly the precondition
        // for checkItemCount()'s underflow defect.
        contiguous=true;
        auto checkIt=orderIt;
        for (size_t i=0;i<widgets.size();++i)
        {
            if (checkIt==order.end() || checkIt->widget()!=widgets[i])
            {
                contiguous=false;
                break;
            }
            ++checkIt;
        }
    }

    if (contiguous)
    {
        m_llist->insertWidgetsAfter(widgets,afterWidget);
    }
    else
    {
        // Fall back to placing items one at a time -- correct regardless of ordering, just
        // O(n^2) for this batch. Each item is already registered in the container above, so
        // insertItemToContainer() here only re-derives its (now authoritative) individual
        // anchor; it does not insert a duplicate.
        if (fwlvDebugEnabled())
        {
            std::cerr << "CHAT-FWLV-DEBUG: insertContinuousItems() batch of " << batch.size()
                       << " items is not contiguous with the existing sort order, falling back "
                          "to per-item insert" << std::endl;
        }
        for (const auto& item : batch)
        {
            m_llist->insertWidgetAfter(item.widget(),insertItemToContainer(item,true));
        }
    }

    checkInvariants("insertContinuousItems");
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
int FlyweightListView_p<ItemT,OrderComparer,IdComparer>::listOtherSize(int viewportOther, int hintOther) const noexcept
{
    const auto otherPolicy=isHorizontal() ? m_vbarPolicy : m_hbarPolicy;
    if (otherPolicy==Qt::ScrollBarAlwaysOff)
    {
        return viewportOther;
    }
    return std::max(hintOther,viewportOther);
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::resizeList(const char* caller)
{
    auto newSize=oprop(m_llist->sizeHint(),OProp::size);
    QSize listSize;
    auto otherSize=listOtherSize(oprop(m_view,OProp::size,true),oprop(m_llist->sizeHint(),OProp::size,true));
    setOProp(listSize,OProp::size,otherSize,true);
    setOProp(listSize,OProp::size,newSize);
    if (m_llist->size()!=listSize)
    {
        if (fwlvDebugEnabled())
        {
            auto oldListSize=m_llist->size();
            std::cerr << "CHAT-FWLV-DEBUG: resizeList[" << caller << "]() m_llist.size ("
                       << oldListSize.width() << "x" << oldListSize.height() << ") -> ("
                       << listSize.width() << "x" << listSize.height() << ") (sizeHint main="
                       << newSize << ") m_atEnd=" << m_atEnd << " m_atBegin=" << m_atBegin
                       << std::endl;
        }
#if 0
        qDebug() << printCurrentDateTime() << ": FlyweightListView_p::resizeList()  " << m_obj << " set size " << listSize;
#endif
        m_llist->resize(listSize);
        clampOtherAxisPos();
        compensateSizeChange();
    }
    else if (fwlvDebugEnabled())
    {
        std::cerr << "CHAT-FWLV-DEBUG: resizeList[" << caller << "]() no change, m_llist.size "
                      "already (" << listSize.width() << "x" << listSize.height() << ")"
                   << std::endl;
    }
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::clear(bool onDestroy)
{
    cancelSmoothFollow("clear");
    m_batchBulk=true;

    const auto& order=itemOrder();

    // the widgets of the index, to drop any that m_llist->clear() does not reach (see below)
    std::vector<QWidget*> indexWidgets;

    if (!onDestroy)
    {
        indexWidgets.reserve(itemsCount());
        for (auto&& it : order)
        {
            auto* widget=it.widget();
            indexWidgets.push_back(widget);

            if (m_removeItemCb)
            {
                m_removeItemCb(widget);
            }

            // Widget is dropped (hidden + deleteLater()) below by m_llist->clear(), so there is
            // no need to also take/unlink it from m_llist item by item first -- that would only
            // pay for a redundant reparent (see destroyWidgetFast()) and linked-list bookkeeping
            // that m_llist->clear() is about to discard wholesale anyway.
            PointerHolder::clearProperty(widget,ItemT::Property);
            widget->removeEventFilter(&m_qobjectHelper);
            QObject::disconnect(widget,nullptr,&m_qobjectHelper,nullptr);
        }
    }

    m_llist->blockSignals(true);
    m_llist->clear(ItemT::dropWidgetHandler());

    // m_llist->clear() walks the chain from its head: the widgets of an orphaned part of it are
    // not dropped and would stay children of m_llist for good. A reload is how an owner heals such
    // a list (see isStructurallyConsistent()), so drop them here.
    size_t strays=0;
    for (auto* widget : indexWidgets)
    {
        if (m_llist->dropStrayWidget(widget,ItemT::dropWidgetHandler()))
        {
            ++strays;
        }
    }
    if (strays!=0 && fwlvDebugEnabled())
    {
        std::cerr << "CHAT-FWLV-DEBUG[clear]: dropped " << strays
                   << " widgets unreachable from the head of the linked list" << std::endl;
    }

    if (!onDestroy)
    {
        m_llist->move(0,0);
        QSize newListSize;
        setOProp(newListSize,OProp::size,oprop(m_llist->sizeHint(),OProp::size));
        setOProp(newListSize,OProp::size,oprop(m_view,OProp::size,true),true);
        m_llist->resize(newListSize);
    }
    m_llist->blockSignals(false);

    m_items.clear();

    m_listSize=m_llist->size();
    m_firstViewportItemID=ItemT::defaultId();
    m_firstViewportSortValue=ItemT::defaultSortValue();
    m_lastViewportItemID=ItemT::defaultId();
    m_lastViewportSortValue=ItemT::defaultSortValue();
    m_wheelOffsetAccumulated=0.0f;
    m_wheelOffsetAccumulatedOther=0.0f;
    m_atBegin=true;
    m_atEnd=true;
    m_followLimitId.reset();
    m_atFollowLimit=false;
    m_firstItem=nullptr;
    m_lastItem=nullptr;
    m_firstWidgetPos=0;
    m_prefetchItemWindow=m_prefetchItemWindowHint;
    m_currentBatchCountBefore=0;
    m_currentBatchCountAfter=0;
    m_maxSortValueSet=false;
    m_minSortValueSet=false;

    m_cleared=true;
    m_jumpEdge->setVisible(false);
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::scroll(int delta)
{
    auto oldPos=oprop(m_llist,OProp::pos);

    if (m_smooth.active)
    {
        // wheelEvent() calls scroll() even for a gesture that has no main-axis component
        if (delta==0)
        {
            return;
        }

        // Scrolling towards the end while the view is on its way there: just get there.
        // Scrolling away is explicit positioning and cancels the animation in scrollTo() below.
        if (m_stick==Direction::END && delta>0)
        {
            finishSmoothFollow("userScrollTowardsEnd");
        }
    }

    auto cb=[delta](int minPos, int maxPos, int oldPos)
    {
        std::ignore=minPos;
        std::ignore=maxPos;
        return oldPos-delta;
    };

    scrollTo(cb);

    if (oprop(m_llist,OProp::pos)!=oldPos)
    {
        mainBarHolder()->notifyUserScrolled();

        if (m_userScrolledCb)
        {
            m_userScrolledCb();
        }
    }
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::wheelEvent(QWheelEvent *event)
{
    auto numPixels = event->pixelDelta();
    auto angleDelta = event->angleDelta();

    int scrollOther=0;
    int scrollMain=0;

#ifndef Q_WS_X11 // Qt documentation says that on X11 pixelDelta() is unreliable and should not be used
   if (!numPixels.isNull())
   {
       scrollMain=oprop(numPixels,OProp::pos);
       scrollOther=oprop(numPixels,OProp::pos,true);
   }
   else if (!angleDelta.isNull())
#endif
   {
       auto evalOffset=[this,&angleDelta](float& accumulated, bool other)
       {
           auto deltaPos=qreal(oprop(angleDelta,OProp::pos,other));
           auto scrollLines=QApplication::wheelScrollLines();
           auto numStepsU = m_singleStep * scrollLines * deltaPos / 120;
           if (qAbs(accumulated)>std::numeric_limits<float>::epsilon()
               &&
               (numStepsU/accumulated)<0
               )
           {
               accumulated=0.0f;
           }
           accumulated+=numStepsU;
           auto numSteps=static_cast<int>(accumulated);
           accumulated-=numSteps;

           return numSteps;
       };

       scrollMain=evalOffset(m_wheelOffsetAccumulated,false);
       scrollOther=evalOffset(m_wheelOffsetAccumulatedOther,true);
   }

   // Captured before m_scrollWheelHorizontal/isVertical() below can zero scrollOther, and before
   // it gets used: this is whether the GESTURE asked to move the other axis at all, which is what
   // decides accept()/ignore() at the end -- see there for why only the other axis is considered.
   const bool otherRequested=scrollOther!=0;
   const auto otherPosBefore=oprop(m_llist->pos(),OProp::pos,true);

   scroll(-scrollMain);

   if (isVertical() && !m_scrollWheelHorizontal)
   {
       scrollOther=0;
   }

   if (
           m_scrollWheelHorizontal
           &&
           isHorizontal()
           &&
           m_view->height()>=m_llist->height()
           &&
           m_view->width()<m_llist->width()
           )
   {
        scroll(-scrollOther);
   }
   else if (scrollOther!=0)
   {
       if (isHorizontal())
       {
           m_vbar->setValue(m_vbar->value()-scrollOther);
       }
       else
       {
           m_hbar->setValue(m_hbar->value()-scrollOther);
       }
   }

   // A plain main-axis wheel notch (an ordinary vertical mouse-wheel/touchpad scroll on a vertical
   // list, or horizontal on a horizontal one -- the overwhelming majority of events) never asked
   // to move the other axis at all, so it is always consumed exactly as before, edge of the list
   // or not. Only when the gesture DID ask for the other axis (a diagonal/horizontal touchpad
   // swipe) and that had no effect here -- no range, disabled, or already at that axis's bound --
   // is it released to the parent, same chaining rule as ChatMessageTextBrowser::wheelEvent().
   if (!otherRequested || oprop(m_llist->pos(),OProp::pos,true)!=otherPosBefore)
   {
       event->accept();
   }
   else
   {
       event->ignore();
   }
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::scrollTo(const std::function<int (int, int, int)> &cb)
{
#if 0
    qDebug() << printCurrentDateTime() << ": FlyweightListView_p::scrollTo() " << m_obj;
#endif
    // Every explicit positioning (user scroll, scrollToItem(), scrollToEdge(), ...) funnels through
    // here, and all of it takes over from the animation: stop it where it is. followStickEdge() and
    // updateStickingPositions() are the only internal callers that must not, and they bail out
    // before reaching this point while animating.
    const bool smoothWasActive=m_smooth.active;
    if (smoothWasActive)
    {
        cancelSmoothFollow("scrollTo");
    }

    auto [minPos,maxPos]=scrollRange();

    auto pos=m_llist->pos();
    auto posCoordinate=oprop(pos,OProp::pos);
    auto newCoordinate=cb(minPos,maxPos,posCoordinate);

    newCoordinate=qBound(minPos,newCoordinate,maxPos);
    if (newCoordinate!=posCoordinate)
    {
        setOProp(pos,OProp::pos,newCoordinate);
        if (fwlvDebugEnabled())
        {
            std::cerr << "CHAT-DEBUG " << printCurrentDateTime().toStdString()
                       << " scrollTo() moving m_llist " << posCoordinate << " -> " << newCoordinate
                       << std::endl;
        }
        m_llist->move(pos);
        viewportUpdated();
    }
    else if (smoothWasActive)
    {
        // nothing moved, but the animation state changed: refresh m_atEnd, the JumpEdge, etc.
        viewportUpdated();
    }
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::scrollToEdge(Direction direction)
{
    auto cb=[direction](int minPos, int maxPos, int oldPos)
    {
        std::ignore=oldPos;
        switch (direction)
        {
            case Direction::END:
                return minPos; // because pos is negative
                break;

            case Direction::HOME:
                return maxPos; // because pos is negative
                break;

            default:
                break;
        }

        return 0;
    };

    scrollTo(cb);
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::setFollowLimit(const typename ItemT::IdType &id)
{
    // Deliberately no keepCurrentConfiguration() here: it overwrites the m_atEnd snapshot that
    // compensateSizeChange() must still see unchanged (see resizeList()'s caller comments).
    m_followLimitId=id;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::clearFollowLimit()
{
    m_followLimitId.reset();
    m_atFollowLimit=false;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
std::optional<typename ItemT::IdType> FlyweightListView_p<ItemT,OrderComparer,IdComparer>::followLimit() const
{
    return m_followLimitId;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
std::optional<int> FlyweightListView_p<ItemT,OrderComparer,IdComparer>::followLimitViewPos() const
{
    if (!m_followLimitId)
    {
        return std::nullopt;
    }

    // Same lookup as itemViewOffset(): the item's begin in viewport coordinates.
    const auto& idx=itemIdx();
    auto it=idx.find(*m_followLimitId);
    if (it==idx.end())
    {
        return std::nullopt;
    }
    auto widget=it->widget();
    if (!widget || widget->parent()!=m_llist)
    {
        return std::nullopt;
    }
    return oprop(m_llist->pos(),OProp::pos)+oprop(widget->pos(),OProp::pos);
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::followStickEdge()
{
    if (m_smooth.active)
    {
        // already on the way, and the animation re-evaluates the target on every frame
        return;
    }

    if (m_stick!=Direction::END || !m_followLimitId)
    {
        scrollToEdge(m_stick);
        return;
    }

    // The limit item still below (or exactly at) the viewport top caps the scroll so that its top
    // lands at the viewport top at most. One already above the top (the user scrolled past it)
    // limits nothing -- following never yanks the view back up.
    auto limitPos=followLimitViewPos();
    auto cb=[limitPos](int minPos, int maxPos, int oldPos)
    {
        std::ignore=maxPos;
        if (limitPos && *limitPos>=0)
        {
            return std::max(minPos,oldPos-*limitPos);
        }
        return minPos;
    };

    if (fwlvDebugEnabled())
    {
        std::cerr << "CHAT-FWLV-DEBUG: followStickEdge() limit "
                   << (limitPos ? std::to_string(*limitPos) : std::string("<not laid out/not loaded>"))
                   << std::endl;
    }
    scrollTo(cb);
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
bool FlyweightListView_p<ItemT,OrderComparer,IdComparer>::isFollowingStickEdge() const
{
    if (m_stick==Direction::END)
    {
        if (isAtEnd() || m_smooth.active)
        {
            return true;
        }
        if (m_followLimitId)
        {
            auto pos=followLimitViewPos();
            return pos && std::abs(*pos)<=1;
        }
        return false;
    }
    return isAtBegin();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
std::pair<int,int> FlyweightListView_p<ItemT,OrderComparer,IdComparer>::scrollRange() const
{
    auto viewportSize=oprop(m_view,OProp::size);
    auto listSize=oprop(m_llist,OProp::size);

    int minPos=0;
    int maxPos=0;
    if (listSize>viewportSize)
    {
        minPos=viewportSize-listSize;
        minPos=std::max(minPos,-listSize);
    }
    else if (m_stick==Direction::END)
    {
        minPos=viewportSize-listSize;
        maxPos=minPos;
    }
    return {minPos,maxPos};
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::scrollToLocalEnd()
{
    if (m_smooth.active)
    {
        // Already animating to the end, let it carry on (towards the very end, past any follow
        // limit, as scrollToEdge() would go) instead of snapping. This is what makes a sender's own
        // message, which is inserted and then jumped to, scroll in like any other.
        m_smooth.toTrueEnd=true;
        if (fwlvDebugEnabled())
        {
            std::cerr << "CHAT-FWLV-DEBUG: smooth jumpToEdge(END) while animating -> toTrueEnd, lag="
                       << m_smooth.lag << std::endl;
        }
        return;
    }
    scrollToEdge(Direction::END);
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
int FlyweightListView_p<ItemT,OrderComparer,IdComparer>::followTargetPos() const
{
    auto minPos=scrollRange().first;
    if (m_stick!=Direction::END || !m_followLimitId || m_smooth.toTrueEnd)
    {
        return minPos;
    }

    // Same rule as followStickEdge(): a limit item whose top is still at or below the viewport top
    // caps the scroll so that its top lands on the viewport top at most.
    auto limitPos=followLimitViewPos();
    if (limitPos && *limitPos>=0)
    {
        return std::max(minPos,oprop(m_llist,OProp::pos)-*limitPos);
    }
    return minPos;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
int FlyweightListView_p<ItemT,OrderComparer,IdComparer>::smoothMaxLag() const
{
    return std::max(oprop(m_view,OProp::size),1);
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
bool FlyweightListView_p<ItemT,OrderComparer,IdComparer>::canAnimateSmoothFollow() const
{
    if (!m_smooth.enabled || m_stick!=Direction::END || fwlvSmoothKilled())
    {
        return false;
    }
    if (!m_view->isVisible())
    {
        return false;
    }
    auto* window=m_obj->window();
    return window==nullptr || !window->isMinimized();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::captureSmoothAnchor(bool lastItemInsteadOfViewport)
{
    m_smoothAnchorId.reset();
    const ItemT* item=lastItemInsteadOfViewport?lastItem():lastViewportItem();
    if (item && item->widget())
    {
        m_smoothAnchorId=item->id();
        m_smoothAnchorTop=oprop(item->widget(),OProp::pos);
    }
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
bool FlyweightListView_p<ItemT,OrderComparer,IdComparer>::isSmoothAppendEligible() const
{
    // Everything here must hold for the batch being closed to be treated as an append to a view
    // that is following its end: a single live insertion (not a fetched/loaded batch, see
    // m_batchBulk), a view that was flush with the end before the insertion (m_atEnd is the
    // pre-change snapshot, same as the instant path in compensateSizeChange() relies on), and a
    // new last item after the one that was last before the batch. Items are compared by id, so a
    // dedup remove+reinsert of the same last message is not an append.
    if (!m_ignoreUpdates || !m_batchLiveInsert || m_batchBulk || !m_atEnd || !m_batchPrevLastId)
    {
        return false;
    }
    if (!canAnimateSmoothFollow())
    {
        return false;
    }
    const auto* last=lastItem();
    if (last==nullptr || !(last->id()!=*m_batchPrevLastId))
    {
        return false;
    }
    return hasItem(*m_batchPrevLastId);
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
bool FlyweightListView_p<ItemT,OrderComparer,IdComparer>::compensateSmoothFollow()
{
    // Called by compensateSizeChange() right after m_llist was resized, either to start the
    // animation for an append (!active) or to absorb any size change while it runs (active).
    //
    // The list is moved so that the anchor item's top edge stays exactly where it was on screen.
    // That makes an append at the tail leave the visible content untouched while the target moves
    // up by the appended size, i.e. grows the offset between them (the lag) by exactly that.
    // Anything above the anchor changing (top trimming, in-place growth) moves the list along with
    // the target and leaves the lag as it was; anything below it (the bubble that is just being
    // revealed settling to its final size) adds to the lag.
    const bool wasActive=m_smooth.active;

    if (!canAnimateSmoothFollow())
    {
        if (wasActive)
        {
            finishSmoothFollow("cannotAnimate");
            return true;
        }
        return false;
    }

    const ItemT* anchor=nullptr;
    if (m_smoothAnchorId)
    {
        const auto& idx=itemIdx();
        if (auto it=idx.find(*m_smoothAnchorId); it!=idx.end() && it->widget())
        {
            anchor=&(*it);
        }
    }

    const auto target=followTargetPos();
    const auto curPos=oprop(m_llist,OProp::pos);
    int newPos=curPos;
    if (anchor)
    {
        auto delta=m_smoothAnchorTop-oprop(anchor->widget(),OProp::pos);
        if (!wasActive && delta!=0)
        {
            // Something at or above the last item changed in the same batch, so this is not a plain
            // append and the anchor cannot be trusted to mean "nothing on screen moved".
            if (fwlvDebugEnabled())
            {
                std::cerr << "CHAT-FWLV-DEBUG: smooth start refused, anchor moved by " << delta
                           << std::endl;
            }
            return false;
        }
        newPos=curPos+delta;
    }
    else if (wasActive)
    {
        // anchor gone (removed): keep the lag, the content is not preserved across this change
        newPos=target+static_cast<int>(std::lround(m_smooth.lag));
    }
    else
    {
        return false;
    }

    auto lag=newPos-target;
    if (lag<1)
    {
        if (wasActive)
        {
            finishSmoothFollow("noLag");
            return true;
        }
        // nothing to animate, the instant path handles it
        return false;
    }

    const auto maxLag=smoothMaxLag();
    if (lag>maxLag)
    {
        if (fwlvDebugEnabled())
        {
            std::cerr << "CHAT-FWLV-DEBUG: smooth lag " << lag << " capped to " << maxLag << std::endl;
        }
        lag=maxLag;
        newPos=target+lag;
    }

    if (fwlvDebugEnabled())
    {
        std::cerr << "CHAT-FWLV-DEBUG: smooth " << (wasActive?"compensate":"start") << " pos "
                   << curPos << " -> " << newPos << " target=" << target << " lag="
                   << m_smooth.lag << " -> " << lag << " listSize=" << oprop(m_llist,OProp::size)
                   << std::endl;
    }

    if (newPos!=curPos)
    {
        auto pos=m_llist->pos();
        setOProp(pos,OProp::pos,newPos);
        m_llist->move(pos);
    }
    m_smooth.lag=lag;
    captureSmoothAnchor(false);

    if (!wasActive)
    {
        m_smooth.active=true;
        m_smoothTicker.startTicking();
    }
    return true;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::clampSmoothLag()
{
    auto target=followTargetPos();
    auto curPos=oprop(m_llist,OProp::pos);
    auto lag=curPos-target;
    if (lag<=0)
    {
        finishSmoothFollow("clamped");
        return;
    }

    const auto maxLag=smoothMaxLag();
    if (lag>maxLag)
    {
        lag=maxLag;
        auto pos=m_llist->pos();
        setOProp(pos,OProp::pos,target+lag);
        m_llist->move(pos);
    }
    m_smooth.lag=lag;
    captureSmoothAnchor(false);
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::onSmoothFollowTick(int dtMs)
{
    if (!m_smooth.active)
    {
        m_smoothTicker.stopTicking();
        return;
    }
    if (m_ignoreUpdates)
    {
        // in the middle of a batch, the geometry is not settled
        return;
    }
    if (!canAnimateSmoothFollow())
    {
        finishSmoothFollow("cannotAnimate");
        return;
    }

    const auto target=followTargetPos();
    const auto curPos=oprop(m_llist,OProp::pos);

    // The offset is always what the list position says it is. m_smooth.lag only carries the
    // fractional part that rounding to whole pixels would otherwise lose between frames.
    double lag=curPos-target;
    if (std::abs(lag-m_smooth.lag)<1.0)
    {
        lag=m_smooth.lag;
    }

    const double maxLag=smoothMaxLag();
    if (lag>maxLag)
    {
        lag=maxLag;
    }

    // Exponential approach: each frame covers a fixed fraction of what is left, so a message
    // appended meanwhile just makes the next steps larger, and the minimum speed keeps the tail
    // from crawling. Time based, so independent of the frame rate.
    const double dt=std::min(dtMs,64);
    const double tau=std::max(m_smooth.durationMs/4.0,1.0);
    const double step=std::max(lag*(1.0-std::exp(-dt/tau)),FlyweightListView<ItemT>::SmoothFollowMinSpeed*dt);
    const double newLag=std::max(lag-step,0.0);

    if (fwlvSmoothTraceEnabled())
    {
        std::cerr << "CHAT-FWLV-SMOOTH: tick dt=" << dtMs << " target=" << target << " pos=" << curPos
                   << " lag=" << lag << " -> " << newLag << std::endl;
    }

    if (newLag<=0.5)
    {
        finishSmoothFollow("reached");
        return;
    }

    m_smooth.lag=newLag;
    const auto newPos=target+static_cast<int>(std::lround(newLag));
    if (newPos!=curPos)
    {
        auto pos=m_llist->pos();
        setOProp(pos,OProp::pos,newPos);
        m_llist->move(pos);
    }
    captureSmoothAnchor(false);

    // not viewportUpdated(): that would run checkItemCount() on every frame
    informViewportUpdated();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::finishSmoothFollow(const char* reason)
{
    if (!m_smooth.active)
    {
        return;
    }

    if (fwlvDebugEnabled())
    {
        std::cerr << "CHAT-FWLV-DEBUG: smooth finish (" << reason << ") lag=" << m_smooth.lag
                   << std::endl;
    }

    // the target still depends on toTrueEnd, so clear the flags only after reading it
    m_smoothTicker.stopTicking();
    const auto target=followTargetPos();
    m_smooth.active=false;
    m_smooth.toTrueEnd=false;
    m_smooth.lag=0;
    m_smoothAnchorId.reset();

    if (oprop(m_llist,OProp::pos)!=target)
    {
        auto pos=m_llist->pos();
        setOProp(pos,OProp::pos,target);
        m_llist->move(pos);
    }

    // refreshes m_atEnd, the scroll bars and the JumpEdge, and runs whatever checkItemCount()
    // held back (a no-op while a batch is open: endUpdate() does it)
    viewportUpdated();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::cancelSmoothFollow(const char* reason) noexcept
{
    if (!m_smooth.active)
    {
        return;
    }

    if (fwlvDebugEnabled())
    {
        std::cerr << "CHAT-FWLV-DEBUG: smooth cancel (" << reason << ") lag=" << m_smooth.lag
                   << std::endl;
    }

    m_smoothTicker.stopTicking();
    m_smooth.active=false;
    m_smooth.toTrueEnd=false;
    m_smooth.lag=0;
    m_smoothAnchorId.reset();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::setSmoothFollowEnabled(bool enable)
{
    if (m_smooth.enabled==enable)
    {
        return;
    }
    if (!enable)
    {
        finishSmoothFollow("disabled");
    }
    m_smooth.enabled=enable;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::onHidden()
{
    finishSmoothFollow("hidden");
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
bool FlyweightListView_p<ItemT,OrderComparer,IdComparer>::scrollToItem(const typename ItemT::IdType &id, int offset)
{
#if 0
    qDebug() << printCurrentDateTime() << ": Scroll to item "<<id<<" offset "<<offset;
#endif
    const auto& idx=itemIdx();
    auto it=idx.find(id);
    if (it==idx.end())
    {
        return false;
    }

    auto cb=[offset,&it,this](int minPos, int maxPos, int oldPos)
    {
        auto widget=it->widget();
        if (widget && widget->parent()==m_llist)
        {
            QPoint widgetListPos=widget->pos();
            auto widgetViewPos=oprop(m_llist->mapToParent(widgetListPos),OProp::pos);
            auto widgetBegin=oldPos-widgetViewPos;
            int newPos=widgetBegin-offset;
            newPos=qBound(minPos,newPos,maxPos);
            return newPos;
        };

        return oldPos;
    };

    scrollTo(cb);
    return true;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
std::optional<int> FlyweightListView_p<ItemT,OrderComparer,IdComparer>::itemViewOffset(const typename ItemT::IdType &id) const
{
    const auto& idx=itemIdx();
    auto it=idx.find(id);
    if (it==idx.end())
    {
        return std::nullopt;
    }

    auto widget=it->widget();
    if (!widget || widget->parent()!=m_llist)
    {
        return std::nullopt;
    }

    // scrollToItem() lands the widget's viewport begin (m_llist position + widget position
    // within m_llist) at -offset, so the offset reproducing the current position is its negation.
    const auto listPos=oprop(m_llist->pos(),OProp::pos);
    const auto widgetListPos=oprop(widget->pos(),OProp::pos);
    return -(listPos+widgetListPos);
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
bool FlyweightListView_p<ItemT,OrderComparer,IdComparer>::scrollToItemEdge(const typename ItemT::IdType &id, Direction direction)
{
    const auto& idx=itemIdx();
    auto it=idx.find(id);
    if (it==idx.end())
    {
        return false;
    }

    // Same "widget's viewport position == oldPos-mapToParent(widgetListPos)" identity
    // scrollToItem() uses, simplified: since m_llist's own current position appears on both
    // sides of that subtraction, it cancels out, leaving -widgetListPos for the HOME case
    // (offset=0 -- the item's own top flush with the viewport top). For END, the item's own
    // bottom (widgetListPos+widgetSize) must land flush with the viewport bottom (viewSize),
    // i.e. widgetListPos+newPos+widgetSize==viewSize.
    auto cb=[direction,&it,this](int minPos, int maxPos, int oldPos)
    {
        auto widget=it->widget();
        if (!widget || widget->parent()!=m_llist)
        {
            return oldPos;
        }

        const auto widgetListPos=oprop(widget->pos(),OProp::pos);

        int newPos=-widgetListPos;
        if (direction==Direction::END)
        {
            const auto widgetSize=oprop(widget,OProp::size);
            const auto viewSize=oprop(m_view,OProp::size);
            newPos=viewSize-widgetSize-widgetListPos;
        }
        return qBound(minPos,newPos,maxPos);
    };

    scrollTo(cb);
    return true;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
bool FlyweightListView_p<ItemT,OrderComparer,IdComparer>::itemFitsViewport(const typename ItemT::IdType &id) const
{
    const auto& idx=itemIdx();
    auto it=idx.find(id);
    if (it==idx.end())
    {
        return false;
    }

    auto widget=it->widget();
    if (!widget)
    {
        return false;
    }

    return oprop(widget,OProp::size)<=oprop(m_view,OProp::size);
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
bool FlyweightListView_p<ItemT,OrderComparer,IdComparer>::ensureItemVisible(const typename ItemT::IdType &id, bool centerIfHidden)
{
    const auto& idx=itemIdx();
    auto it=idx.find(id);
    if (it==idx.end())
    {
        return false;
    }

    // Same building blocks as scrollToItem()/scrollToItemEdge(): m_llist's own current position
    // (oldPos, read fresh inside scrollTo()'s callback) plus the widget's fixed position within
    // m_llist gives the widget's CURRENT viewport-relative extent [begin,end) -- from there we
    // can tell whether it is already fully visible, only partially clipped, or entirely
    // off-screen, and move only as much as each case actually needs.
    auto cb=[centerIfHidden,&it,this](int minPos, int maxPos, int oldPos)
    {
        auto widget=it->widget();
        if (!widget || widget->parent()!=m_llist)
        {
            return oldPos;
        }

        const auto viewSize=oprop(m_view,OProp::size);
        if (viewSize<=0)
        {
            return oldPos;
        }

        const auto widgetListPos=oprop(widget->pos(),OProp::pos);
        const auto widgetSize=oprop(widget,OProp::size);
        const auto begin=oldPos+widgetListPos;
        const auto end=begin+widgetSize;

        if (begin>=0 && end<=viewSize)
        {
            // already fully visible, nothing to do
            return oldPos;
        }

        int newPos=oldPos;
        if (centerIfHidden && (end<=0 || begin>=viewSize) && widgetSize<viewSize)
        {
            // entirely off-screen and asked to center: split the leftover space evenly.
            newPos=(viewSize-widgetSize)/2-widgetListPos;
        }
        else if (begin<0 || widgetSize>viewSize)
        {
            // clipped at (or hidden past) the top, or too tall to ever fit: align its own top
            // with the viewport top -- same alignment scrollToItemEdge(HOME) uses.
            newPos=-widgetListPos;
        }
        else
        {
            // clipped at (or hidden past) the bottom: align its own bottom with the viewport
            // bottom -- same alignment scrollToItemEdge(END) uses.
            newPos=viewSize-widgetSize-widgetListPos;
        }

        return qBound(minPos,newPos,maxPos);
    };

    scrollTo(cb);
    return true;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::keepCurrentConfiguration()
{
    m_listSize=m_llist->size();
    m_viewSize=m_view->size();

#if 0
    qDebug() << printCurrentDateTime() << ": FlyweightListView_p::keepCurrentConfiguration()  " << m_obj << " m_viewSize=" << m_viewSize<< " m_listSize="<<m_listSize;
#endif

    auto keep=[](const ItemT* item, typename ItemT::IdType& id, typename ItemT::SortValueType& sortValue)
    {
        if (item)
        {
            id=item->id();
            sortValue=item->sortValue();
        }
        else
        {
            id=ItemT::defaultId();
            sortValue=ItemT::defaultSortValue();
        }
    };

    const auto* item=firstViewportItem();
    bool firstFound=item!=nullptr;

    if (item && item->widget())
    {
        m_firstWidgetPos=oprop(item->widget(),OProp::pos);
    }
    else
    {
        m_firstWidgetPos=0;
#if 0
        qDebug()  <<  printCurrentDateTime() << ": FlyweightListView_p::keepCurrentConfiguration()  " << m_obj << " first view item not found";
#endif
    }

    keep(item,m_firstViewportItemID,m_firstViewportSortValue);
    item=lastViewportItem();
    keep(item,m_lastViewportItemID,m_lastViewportSortValue);

    if (item && item->widget())
    {
        // Mirrors m_firstWidgetPos above, for compensateSizeChange()'s stick==END branch: the
        // last viewport item's bottom edge (within m_llist's coordinate space) is what that
        // branch keeps fixed, so an in-place size change anywhere at or above it shifts the
        // list up instead of pushing the tail down. See compensateSizeChange() for the branch
        // that consumes this.
        m_lastWidgetEdge=oprop(item->widget(),OProp::edge);
    }
    else
    {
        m_lastWidgetEdge=0;
    }

    m_atBegin=isAtBegin();
    m_atEnd=isAtEnd();

    // Pinned with the follow limit item's top at the viewport top (see followStickEdge()): the
    // sticking edge is "reached" even though the list end is still below the viewport.
    m_atFollowLimit=false;
    if (m_stick==Direction::END && !m_atEnd && m_followLimitId)
    {
        auto limitPos=followLimitViewPos();
        m_atFollowLimit=limitPos && std::abs(*limitPos)<=1;
    }

    if (fwlvDebugEnabled())
    {
        std::cerr << "CHAT-FWLV-DEBUG: keepCurrentConfiguration() firstViewportItem="
                   << (firstFound ? "found" : "null") << " lastViewportItem="
                   << (item!=nullptr ? "found" : "null") << " m_firstWidgetPos=" << m_firstWidgetPos
                   << " m_lastWidgetEdge=" << m_lastWidgetEdge
                   << " llist.pos=" << oprop(m_llist->pos(),OProp::pos) << " -> m_atBegin="
                   << m_atBegin << " m_atEnd=" << m_atEnd << std::endl;
    }
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
const ItemT* FlyweightListView_p<ItemT,OrderComparer,IdComparer>::itemAtPos(const QPoint &pos) const
{
#if 0
    qDebug() << printCurrentDateTime() << ": itemAtPos() "<<pos << " m_llist->size() " << m_llist->size();
#endif
    const auto* widget=directChildWidgetAt(m_llist,pos);
    return PointerHolder::getProperty<const ItemT*>(widget,ItemT::Property);
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
const ItemT* FlyweightListView_p<ItemT,OrderComparer,IdComparer>::firstViewportItem() const
{
    return itemAtPos(viewportBegin());
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
const ItemT* FlyweightListView_p<ItemT,OrderComparer,IdComparer>::lastViewportItem() const
{
    auto edge=oprop(m_view,OProp::size);
    if (edge!=0)
    {
        --edge;
    }
    QPoint viewLastPos;

    switch (m_itemsAlignment)
    {
        case(FlyweightListViewAlignment::Center):
        {
            setOProp(viewLastPos,OProp::pos,oprop(m_view,OProp::size,true)/2,true);
        }
        break;

        case(FlyweightListViewAlignment::Begin):
        {
            setOProp(viewLastPos,OProp::pos,0,true);
        }
        break;

        case(FlyweightListViewAlignment::End):
        {
            setOProp(viewLastPos,OProp::pos,oprop(m_view,OProp::size,true) - 1,true);
        }
        break;
    }

    setOProp(viewLastPos,OProp::pos,edge);

    auto listLastViewportPoint=m_llist->mapFromParent(viewLastPos);

#ifdef UISE_DESKTOP_FLYWEIGHTLISTVIEW_DEBUG
    qDebug << printCurrentDateTime() << ": lastViewportItem() listLastViewportPoint "<<listLastViewportPoint;
#endif

    const auto* item=itemAtPos(listLastViewportPoint);
    if (item==nullptr)
    {
#ifdef UISE_DESKTOP_FLYWEIGHTLISTVIEW_DEBUG
        qDebug() << printCurrentDateTime() << ": lastViewportItem() item not found";
#endif
        item=lastItem();
    }
    return item;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::clearWidget(typename ItemT::WidgetType* widget)
{
    if (!widget)
    {
        return;
    }

    if (m_removeItemCb)
    {
        m_removeItemCb(widget);
    }

    PointerHolder::clearProperty(widget,ItemT::Property);
    m_llist->takeWidget(widget);
    widget->removeEventFilter(&m_qobjectHelper);
    QObject::disconnect(widget,nullptr,&m_qobjectHelper,nullptr);

    ItemT::dropWidget(widget);
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::removeItem(const typename ItemT::IdType &id)
{
    const auto& idx=itemIdx();
    auto it=idx.find(id);
    if (it!=idx.end())
    {
        auto* item=const_cast<ItemT*>(&(*it));
        removeItem(item);
    }
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::removeItem(ItemT* item)
{
    clearWidget(item->widget());

    auto& idx=itemIdx();
    idx.erase(item->id());
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::beginItemRangeChange() noexcept
{
    m_firstItem=firstItem();
    m_lastItem=lastItem();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::endItemRangeChange()
{
    const auto* first=m_firstItem;
    const auto* last=m_lastItem;
    m_firstItem=firstItem();
    m_lastItem=lastItem();

    //! @todo use item comparer
    if (m_firstItem!=first || m_lastItem!=last)
    {
#ifdef UISE_DESKTOP_FLYWEIGHTLISTVIEW_DEBUG
        QString log("Item range changed: ");
        if (m_firstItem)
        {
            log+=QString("first item %1, ").arg(m_firstItem->id());
        }
        else
        {
            log+=QString("no first item, ");
        }
        if (m_lastItem)
        {
            log+=QString("last item %1").arg(m_lastItem->id());
        }
        else
        {
            log+=QString("no last item");
        }
        std::ignore=log;
        qDebug() << log;
#endif

        if (m_itemRangeChangedCb)
        {
            m_itemRangeChangedCb(m_firstItem,m_lastItem);
        }
    }
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::checkItemCount()
{
    if (!m_enableFlyweight)
    {
        return;
    }

    checkInvariants("checkItemCount:enter");

    if (itemsCount()==0)
    {
        // don't request items if the list was not loaded yet
        return;
    }

    auto maxHidden=maxHiddenItemsBeyondEdge();
    auto minPrefetch=prefetchThreshold();
    auto prefetch=prefetchItemCountEffective();

    size_t hiddenBefore=0;
    size_t from=0;
    size_t to=0;
    auto first=firstItem();
    auto firstVisible=firstViewportItem();
    if (first&&firstVisible)
    {
        from=m_llist->widgetSeqPos(first->widget());
        to=m_llist->widgetSeqPos(firstVisible->widget());
        // `first` (sort order) and `firstVisible` (visual hit-test) should never disagree in
        // direction, but if the linked list and the sort-order index have drifted apart (the
        // defects guarded against above/below) `to` can end up less than `from`. On unsigned
        // size_t that wraps to ~2^64 and removeExtraItemsFromBegin() below would try to evict
        // the entire list. Compute signed and clamp instead of trusting the order blindly.
        auto diff=static_cast<std::ptrdiff_t>(to)-static_cast<std::ptrdiff_t>(from);
        if (diff<0)
        {
            if (fwlvDebugEnabled())
            {
                std::cerr << "CHAT-FWLV-DEBUG: checkItemCount() hiddenBefore underflow guarded: "
                             "from=" << from << " to=" << to << std::endl;
            }
            diff=0;
        }
        hiddenBefore=static_cast<size_t>(diff);
    }
    bool canFetchBefore=first && !isBeginLoadedAt(first);

#ifdef UISE_DESKTOP_FLYWEIGHTLISTVIEW_DEBUG
    std::cout << printCurrentDateTime() << ": FlyweightListView_p::checkItemCount hiddenBefore "<<hiddenBefore<<" minPrefetch "<<minPrefetch << " prefetch " << prefetch << " maxHidden "<<maxHidden
             << " m_prefetchItemWindow=" << m_prefetchItemWindow
             << " visibleCount()=" << visibleCount()
             << " m_prefetchScreenCount=" << m_prefetchScreenCount
             << " m_prefetchThresholdRatio=" << m_prefetchThresholdRatio
             << " prefetchItemWindow()="<<prefetchItemWindow()
             << " m_prefetchScreenCount="<<m_prefetchScreenCount
             << " m_currentBatchCountBefore="<<m_currentBatchCountBefore
             << " from="<<from
             << " to="<<to;
#endif

    if ((m_currentBatchCountBefore>0 || hiddenBefore<minPrefetch) && canFetchBefore)
    {
        if (m_requestItemsCb)
        {
            if (hiddenBefore<minPrefetch)
            {
                m_currentBatchCountBefore=m_prefetchScreenCount;
            }
            m_currentBatchCountBefore--;
            if (m_currentBatchCountBefore<0)
            {
                m_currentBatchCountBefore=0;
            }
            m_requestItemsCb(firstItem(),prefetch,Direction::HOME);
        }
    }
    else if (hiddenBefore>maxHidden)
    {
        removeExtraItemsFromBegin(hiddenBefore-maxHidden);
    }

    if (m_smooth.active)
    {
        // Items below the viewport are not hidden content to prefetch or trim here, they are the
        // messages being scrolled into view. finishSmoothFollow() runs viewportUpdated(), which
        // comes back here for the END side once the animation is over.
        return;
    }

    size_t hiddenAfter=0;
    auto last=lastItem();
    auto lastVisible=lastViewportItem();
    size_t fromAfter=0;
    size_t toAfter=0;
    if (last&&lastVisible)
    {
        fromAfter=m_llist->widgetSeqPos(lastVisible->widget());
        toAfter=m_llist->widgetSeqPos(last->widget());
        // Mirrors the hiddenBefore underflow guard above -- see its comment.
        auto diff=static_cast<std::ptrdiff_t>(toAfter)-static_cast<std::ptrdiff_t>(fromAfter);
        if (diff<0)
        {
            if (fwlvDebugEnabled())
            {
                std::cerr << "CHAT-FWLV-DEBUG: checkItemCount() hiddenAfter underflow guarded: "
                             "fromAfter=" << fromAfter << " toAfter=" << toAfter << std::endl;
            }
            diff=0;
        }
        hiddenAfter=static_cast<size_t>(diff);
    }

#ifdef UISE_DESKTOP_FLYWEIGHTLISTVIEW_DEBUG
    std::cout << printCurrentDateTime() << ": FlyweightListView_p::checkItemCount hiddenAfter "<<hiddenAfter
             << " from="<<fromAfter
             << " to="<<toAfter
             << " itemCount="<<itemsCount();
#endif

    bool canFetchAfter=last && (!m_maxSortValueSet || m_orderComparer(last->sortValue(),m_maxSortValue));
    if ((m_currentBatchCountAfter>0 || hiddenAfter<minPrefetch)  && canFetchAfter)
    {
        if (m_requestItemsCb)
        {
            if (hiddenAfter<minPrefetch)
            {
                m_currentBatchCountAfter=m_prefetchScreenCount;
            }
            m_currentBatchCountAfter--;
            if (m_currentBatchCountAfter<0)
            {
                m_currentBatchCountAfter=0;
            }
            m_requestItemsCb(lastItem(),prefetch,Direction::END);
        }
    }
    else if (hiddenAfter>maxHidden)
    {
        removeExtraItemsFromEnd(hiddenAfter-maxHidden);
    }

    if (!canFetchBefore && !canFetchAfter)
    {
        m_currentBatchCountBefore=0;
        m_currentBatchCountAfter=0;
    }
}

#if 0
//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::checkItemCount()
{
    if (!m_enableFlyweight)
    {
        return;
    }

    if (itemsCount()==0)
    {
        // don't request items if the list was not loaded yet
        return;
    }

    auto maxHidden=maxHiddenItemsBeyondEdge();
    auto minPrefetch=prefetchThreshold();
    auto prefetch=prefetchItemCountEffective();

    size_t hiddenBefore=0;
    size_t fromBefore=0;
    size_t toBefore=0;
    auto first=firstItem();
    auto firstVisible=firstViewportItem();
    if (first&&firstVisible)
    {
        fromBefore=m_llist->widgetSeqPos(first->widget());
        toBefore=m_llist->widgetSeqPos(firstVisible->widget());
        hiddenBefore=fromBefore-toBefore;
    }

    size_t hiddenAfter=0;
    auto last=lastItem();
    auto lastVisible=lastViewportItem();
    if (last&&lastVisible)
    {
        auto from=m_llist->widgetSeqPos(lastVisible->widget());
        auto to=m_llist->widgetSeqPos(last->widget());
        hiddenAfter=to-from;
    }

    bool canFetchBefore=first && !isBeginLoadedAt(first);
    bool canFetchAfter=last && (!m_maxSortValueSet || m_orderComparer(last->sortValue(),m_maxSortValue));
    if (!canFetchBefore && !canFetchAfter)
    {
        m_currentBatchCount=0;
    }

// #ifdef UISE_DESKTOP_FLYWEIGHTLISTVIEW_DEBUG
    qDebug() << printCurrentDateTime() << ": FlyweightListView_p::checkItemCount hiddenBefore "<<hiddenBefore<<" minPrefetch "<<minPrefetch << " prefetch " << prefetch << " maxHidden "<<maxHidden
             << " m_prefetchItemWindow=" << m_prefetchItemWindow
             << " visibleCount()=" << visibleCount()
             << " m_prefetchScreenCount=" << m_prefetchScreenCount
             << " m_prefetchThresholdRatio=" << m_prefetchThresholdRatio
             << " prefetchItemWindow()="<<prefetchItemWindow()
             << " m_prefetchScreenCount="<<m_prefetchScreenCount
             << " m_currentBatchCount="<<m_currentBatchCount
             << " canFetchBefore="<<canFetchBefore
             << " canFetchAfter="<<canFetchAfter
             << " from="<<fromBefore
             << " to="<<toBefore;
// #endif

    if ((m_currentBatchCount>0 || hiddenBefore<minPrefetch) && canFetchBefore)
    {
        if (m_requestItemsCb)
        {
            if (hiddenBefore<minPrefetch)
            {
                m_currentBatchCount=m_prefetchScreenCount;
            }
            m_currentBatchCount--;
            if (m_currentBatchCount<0)
            {
                m_currentBatchCount=0;
            }
            m_requestItemsCb(firstItem(),prefetch,Direction::HOME);
        }
    }
    else if (hiddenBefore>maxHidden)
    {
        removeExtraItemsFromBegin(hiddenBefore-maxHidden);
    }

    if ((m_currentBatchCount>0 || hiddenAfter<minPrefetch)  && canFetchAfter)
    {
        if (m_requestItemsCb)
        {
            if (hiddenAfter<minPrefetch)
            {
                m_currentBatchCount=m_prefetchScreenCount;
            }
            m_currentBatchCount--;
            if (m_currentBatchCount<0)
            {
                m_currentBatchCount=0;
            }
            m_requestItemsCb(lastItem(),prefetch,Direction::END);
        }
    }
    else if (hiddenAfter>maxHidden)
    {
        removeExtraItemsFromEnd(hiddenAfter-maxHidden);
    }

#ifdef UISE_DESKTOP_FLYWEIGHTLISTVIEW_DEBUG
    qDebug() << printCurrentDateTime() << ":  item count "<<itemsCount();
#endif
}

#endif

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::removeExtraItemsFromBegin(size_t count)
{
    if (count==0)
    {
        return;
    }

    // Defensive boundary: whatever `count` says, never evict the item currently visible at the
    // top of the viewport, or anything after it. `count` is derived from widgetSeqPos()
    // distances that checkItemCount() already guards against going negative, but stopping at a
    // real viewport boundary here makes "count too large -> whole list disappears" structurally
    // impossible rather than merely unlikely -- belt and braces for the same underflow defect.
    auto boundary=firstViewportItem();

    beginUpdate();

    auto& order=itemOrder();
    for (auto it=order.begin();it!=order.end();)
    {
        if (count--==0)
        {
            break;
        }
        if (boundary!=nullptr && &(*it)==boundary)
        {
            break;
        }
#ifdef UISE_DESKTOP_FLYWEIGHTLISTVIEW_DEBUG
        qDebug() << printCurrentDateTime() << ": Removed item "<<it->sortValue()<< " before viewport";
#endif
        clearWidget(it->widget());
        it=order.erase(it);
    }

    endUpdate();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::removeExtraItemsFromEnd(size_t count)
{
    if (count==0)
    {
        return;
    }

    // Mirrors removeExtraItemsFromBegin()'s boundary guard -- see its comment.
    auto boundary=lastViewportItem();

    beginUpdate();

    auto& order=itemOrder();
    for (auto it=order.rbegin(), nit=it;it!=order.rend(); it=nit)
    {
        if (count--==0)
        {
            break;
        }
        if (boundary!=nullptr && &(*it)==boundary)
        {
            break;
        }

        nit=std::next(it);
#ifdef UISE_DESKTOP_FLYWEIGHTLISTVIEW_DEBUG
        qDebug() << printCurrentDateTime() << ": Removed item "<<it->sortValue()<< " after viewport";
#endif
        clearWidget(it->widget());
        nit = decltype(it){order.erase(std::next(it).base())};
    }

    endUpdate();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::updateScrollBars()
{
    m_vbar->blockSignals(true);
    m_hbar->blockSignals(true);

    switch (m_vbarPolicy)
    {
        case Qt::ScrollBarAlwaysOff:
            m_vbarHolder->setVisible(false);
        break;

        case Qt::ScrollBarAlwaysOn:
            m_vbarHolder->setVisible(true);
            m_vbar->setMaximum(0);
        break;

        case Qt::ScrollBarAsNeeded:
            m_vbarHolder->setVisible(m_view->height()<m_llist->height());
        break;

        default:
        break;
    }
    if (m_view->height()<m_llist->height())
    {
        m_vbar->setMaximum(m_llist->height()-m_view->height());
        m_vbar->setValue(-m_llist->y());
    }
    else
    {
        m_vbar->setValue(0);
        m_vbar->setMaximum(0);
    }

    switch (m_hbarPolicy)
    {
        case Qt::ScrollBarAlwaysOff:
            m_hbarHolder->setVisible(false);
        break;

        case Qt::ScrollBarAlwaysOn:
            m_hbarHolder->setVisible(true);
        break;

        case Qt::ScrollBarAsNeeded:
            m_hbarHolder->setVisible(m_view->width()<m_llist->width());
        break;

        default:
        break;
    }
    if (m_view->width()<m_llist->width())
    {
        m_hbar->setMaximum(m_llist->width()-m_view->width());
        m_hbar->setValue(-m_llist->x());
    }
    else
    {
        m_hbar->setValue(0);
        m_hbar->setMaximum(0);
    }

    m_vbar->blockSignals(false);
    m_hbar->blockSignals(false);
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::applyScrollBarsTransitionNow()
{
    // A scrollbar that just became needed/unneeded changes the viewport's size (unless its
    // holder holds place). Left to m_scrollBarsTimer's 10 ms debounce plus a posted
    // LayoutRequest, the list is painted once at the old viewport size and then re-laid out --
    // a visible horizontal jump of every row when the vertical bar appears. Apply such a
    // transition right away and activate the affected layouts synchronously, so m_view's
    // QResizeEvent (-> onViewportResized()) lands before the next paint.
    if (m_applyingScrollBarsTransition || !m_obj->isVisible())
    {
        return;
    }

    bool vChange=m_vbarPolicy==Qt::ScrollBarAsNeeded
                 && !m_vbarHolder->isHoldPlace()
                 && (m_view->height()<m_llist->height())!=m_vbarHolder->isVisible();
    bool hChange=m_hbarPolicy==Qt::ScrollBarAsNeeded
                 && !m_hbarHolder->isHoldPlace()
                 && (m_view->width()<m_llist->width())!=m_hbarHolder->isVisible();
    if (!vChange && !hChange)
    {
        return;
    }

    m_applyingScrollBarsTransition=true;

    updateScrollBars();

    if (hChange && m_obj->layout()!=nullptr)
    {
        m_obj->layout()->invalidate();
        m_obj->layout()->activate();
    }
    if (vChange)
    {
        auto* l=m_vbarHolder->parentWidget()->layout();
        if (l!=nullptr)
        {
            l->invalidate();
            l->activate();
        }
    }

    m_applyingScrollBarsTransition=false;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
ScrollBarHolder* FlyweightListView_p<ItemT,OrderComparer,IdComparer>::mainBarHolder() const noexcept
{
    return isHorizontal() ? m_hbarHolder : m_vbarHolder;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
ScrollBarHolder* FlyweightListView_p<ItemT,OrderComparer,IdComparer>::otherBarHolder() const noexcept
{
    return isHorizontal() ? m_vbarHolder : m_hbarHolder;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::setScrollBarsAutoHide(bool enable)
{
    m_vbarHolder->setAutoHide(enable);
    m_hbarHolder->setAutoHide(enable);
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
bool FlyweightListView_p<ItemT,OrderComparer,IdComparer>::isScrollBarsAutoHide() const
{
    // Both holders are always kept in sync by setScrollBarsAutoHide(), so either one reflects
    // the current setting.
    return m_vbarHolder->isAutoHide();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::onMainSbarChanged(int value)
{
    auto oldPos=oprop(m_llist,OProp::pos);
    auto diff=-value-oldPos;
    scroll(-diff);
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::onOtherSbarChanged(int value)
{
    auto pos=m_llist->pos();
    setOProp(pos,OProp::pos,-value,true);
    m_llist->move(pos);

    otherBarHolder()->notifyUserScrolled();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::clampOtherAxisPos()
{
    // The OTHER axis's position is normally only ever changed through its scrollbar's
    // valueChanged -> onOtherSbarChanged() above. But updateScrollBars() resets/clamps that bar
    // with blockSignals(true) held, so when the list shrinks along the other axis (e.g. the view
    // widens past the list's width, or the widest item is removed) nothing moves m_llist back:
    // the bar reads a value consistent with the new size while m_llist keeps its old, now
    // out-of-range, position. Call this right after any m_llist->resize() that can change the
    // other-axis size while leaving its position untouched, so the two stay consistent.
    auto pos=m_llist->pos();
    auto otherPos=oprop(pos,OProp::pos,true);
    auto minPos=std::min(0,oprop(m_view,OProp::size,true)-oprop(m_llist,OProp::size,true));
    auto newPos=std::clamp(otherPos,minPos,0);
    if (newPos!=otherPos)
    {
        setOProp(pos,OProp::pos,newPos,true);
        m_llist->move(pos);
    }
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::setPrefetchScreensCount(double value)
{
    m_prefetchScreenCount=value;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
double FlyweightListView_p<ItemT,OrderComparer,IdComparer>::prefetchScreensCount() const noexcept
{
    return m_prefetchScreenCount;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::setPrefetchThresholdRatio(double value)
{
    m_prefetchThresholdRatio=value;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
double FlyweightListView_p<ItemT,OrderComparer,IdComparer>::prefetchThresholdRatio() const noexcept
{
    return m_prefetchThresholdRatio;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::setPrefetchItemCount(size_t value)
{
    m_prefetchItemCount=value;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::resetPrefetchItemCount()
{
    m_prefetchItemCount.reset();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
size_t FlyweightListView_p<ItemT,OrderComparer,IdComparer>::prefetchItemCount() const noexcept
{
    return m_prefetchItemCount.value_or(0);
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
size_t FlyweightListView_p<ItemT,OrderComparer,IdComparer>::prefetchItemCountAuto() noexcept
{
    return prefetchItemWindow();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
size_t FlyweightListView_p<ItemT,OrderComparer,IdComparer>::prefetchItemCountEffective() noexcept
{
    return m_prefetchItemCount.value_or(prefetchItemCountAuto());
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::updateJumpEdgeVisibility()
{
    if (!m_enableJumpEdgeControl)
    {
        m_jumpEdge->setVisible(false);
        return;
    }

    if (m_smooth.active && m_stick==Direction::END)
    {
        // the content below the viewport is being scrolled into view, not left behind
        m_jumpEdge->setVisible(m_jumpEdgeForceVisible);
        updateJumpEdgePosition();
        return;
    }

    const auto& order=itemOrder();
    size_t invisibleCount=0;
    bool showControl=false;

    auto jumpEdgeInvisibleItemCount=m_jumpEdge->badgeText().isEmpty()? m_jumpEdgeInvisibleItemCount : 2;

    // A pure item count misses a single message taller than the viewport -- it only ever
    // contributes 1 to invisibleCount no matter how many screenfuls of it are actually hidden.
    // OR in a height-based rule alongside the item-count one so either is sufficient to show the
    // control. listPos<=0 is how far the list has scrolled past its own top (see
    // updateScrollBars(): m_vbar->setValue(-m_llist->y())), so -listPos is the height hidden
    // above the viewport and listPos+listSize-viewSize is the height hidden below it.
    const auto listPos=oprop(m_llist->pos(),OProp::pos);
    const auto listSize=oprop(m_llist,OProp::size);
    const auto viewSize=oprop(m_view,OProp::size);
    const auto jumpEdgeInvisibleSize=jumpEdgeInvisibleSizeEffective();

    if (m_stick==Direction::HOME)
    {
        const auto hiddenAbove=std::max(-listPos,0);
        if (hiddenAbove>=jumpEdgeInvisibleSize)
        {
            showControl=true;
        }

        auto it=order.find(m_firstViewportSortValue);
        if (it!=order.end())
        {
            for (auto it1=order.begin();it1!=it;++it1)
            {
                invisibleCount++;
                if (invisibleCount==jumpEdgeInvisibleItemCount)
                {
                    showControl=true;
                    break;
                }
            }
        }
    }
    else
    {
        const auto hiddenBelow=std::max(listPos+listSize-viewSize,0);
        if (hiddenBelow>=jumpEdgeInvisibleSize)
        {
            showControl=true;
        }

        // Exclude the last-viewport item itself, matching the HOME branch's own [begin, it)
        // above, which never counts its own boundary item -- this used to start the count AT
        // m_lastViewportSortValue's own hit, so the control showed with one fewer genuinely
        // below-the-fold item than the HOME direction required.
        //
        // Briefly reverted on 2026-08-25 while todo-chat-messages-missing-after-insert.md was
        // open: that bug left trailing items in the index but undrawn, and the off-by-one was
        // the only visual cue they existed. Re-applied once the root cause (the setNextAuto()
        // ordering defect in LinkedListView_p::insertWidgets(), see linkedlistview.cpp) was
        // fixed and confirmed, so the control no longer has to double as a bug indicator.
        auto it=order.find(m_lastViewportSortValue);
        if (it!=order.end())
        {
            ++it;
        }
        for (;it!=order.end();++it)
        {
            invisibleCount++;
            if (invisibleCount==jumpEdgeInvisibleItemCount)
            {
                showControl=true;
                break;
            }
        }
#if 0
        qDebug() << "FlyweightListView_p updateJumpEdgeVisibility "
                           << " invisibleCount="<<invisibleCount
                           << " m_jumpEdgeInvisibleItemCount="<<m_jumpEdgeInvisibleItemCount;
#endif
    }

    m_jumpEdge->setVisible(showControl || m_jumpEdgeForceVisible);
    updateJumpEdgePosition();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::setJumpEdgeClickInterceptor(typename FlyweightListView<ItemT>::JumpEdgeClickInterceptor cb)
{
    m_jumpEdgeClickInterceptor=std::move(cb);
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::setJumpEdgeForceVisible(bool value)
{
    if (m_jumpEdgeForceVisible==value)
    {
        return;
    }
    m_jumpEdgeForceVisible=value;
    updateJumpEdgeVisibility();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
bool FlyweightListView_p<ItemT,OrderComparer,IdComparer>::isJumpEdgeForceVisible() const
{
    return m_jumpEdgeForceVisible;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::updateJumpEdgePosition()
{
    auto r=m_view->rect();
    auto jeSize=m_jumpEdge->size();
    QPoint jePos{r.right()-jeSize.width()-m_jumpEdgeOffset.width(),r.bottom()-jeSize.height()-m_jumpEdgeOffset.height()};

    m_jumpEdge->move(jePos);
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::setJumpEdgeControlEnabled(bool enable)
{
    m_enableJumpEdgeControl=enable;
    updateJumpEdgeVisibility();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
bool FlyweightListView_p<ItemT,OrderComparer,IdComparer>::isJumpEdgeControlEnabled() const
{
    return m_enableJumpEdgeControl;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::setJumpEdgeInvisibleItemCount(size_t value)
{
    m_jumpEdgeInvisibleItemCount=value;
    updateJumpEdgeVisibility();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
size_t FlyweightListView_p<ItemT,OrderComparer,IdComparer>::jumpEdgeInvisibleItemCount() const
{
    return m_jumpEdgeInvisibleItemCount;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::setJumpEdgeInvisibleSize(int value)
{
    m_jumpEdgeInvisibleSize=value;
    updateJumpEdgeVisibility();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::resetJumpEdgeInvisibleSize()
{
    m_jumpEdgeInvisibleSize.reset();
    updateJumpEdgeVisibility();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
int FlyweightListView_p<ItemT,OrderComparer,IdComparer>::jumpEdgeInvisibleSize() const
{
    return m_jumpEdgeInvisibleSize.value_or(0);
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
int FlyweightListView_p<ItemT,OrderComparer,IdComparer>::jumpEdgeInvisibleSizeAuto() const
{
    // One full viewport of hidden content past the edge -- far enough from the edge that the
    // control does not flicker in/out during ordinary scrolling, but still means "there is
    // genuinely another screenful to go", which a pure item count misses for a single message
    // taller than the viewport.
    return oprop(m_view,OProp::size);
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
int FlyweightListView_p<ItemT,OrderComparer,IdComparer>::jumpEdgeInvisibleSizeEffective() const
{
    return m_jumpEdgeInvisibleSize.value_or(jumpEdgeInvisibleSizeAuto());
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::onJumpEdgeClicked()
{
    if (m_jumpEdgeClickInterceptor && m_jumpEdgeClickInterceptor())
    {
        mainBarHolder()->notifyUserScrolled();
        return;
    }

    auto direction=Direction::HOME;
    if (m_jumpEdge->iconDirection()==JumpEdge::IconDirection::Down
        ||
        m_jumpEdge->iconDirection()==JumpEdge::IconDirection::Right
        )
    {
        direction=Direction::END;
    }
    jumpToEdge(direction);
    mainBarHolder()->notifyUserScrolled();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::jumpToEdge(Direction direction, bool forceLongfJump, Qt::KeyboardModifiers modifiers)
{
    // Must stay in lockstep with checkItemCount()'s canFetchBefore/canFetchAfter (this is
    // literally their negation: "nothing more beyond the loaded window" <=> "a local scroll is
    // enough"). checkItemCount() uses the live firstItem()/lastItem() and a strict less-than
    // against m_minSortValue/m_maxSortValue; this used to instead test *exact* equality against
    // the *cached* m_firstItem/m_lastItem. Those two only need to disagree once -- e.g. after a
    // bulk load whose last item's sort value overshoots a stale m_maxSortValue (loadItems()/
    // insertContinuousItems()/insertItems() never adjust it to the new content on their own; the
    // caller must call setMinSortValue()/setMaxSortValue() itself -- see the callers in
    // chatmessagesview.ipp, which do this AFTER loadItems() precisely because clear() DOES reset
    // m_minSortValueSet/m_maxSortValueSet, so setting them any earlier is silently undone) -- for
    // the jump-edge button to trigger a full reload where the scroll-driven prefetch already
    // considers the window complete.
    if (direction==Direction::END)
    {
        auto last=lastItem();
        if (!m_enableFlyweight)
        {
            scrollToLocalEnd();
        }
        else if (isEndLoadedAt(last))
        {
            scrollToLocalEnd();
        }
        else if (m_endRequestCb)
        {
            m_endRequestCb(forceLongfJump,modifiers);
        }
    }
    else
    {
        auto first=firstItem();
        if (!m_enableFlyweight)
        {
            scrollToEdge(Direction::HOME);
        }
        else if (isBeginLoadedAt(first))
        {
            scrollToEdge(Direction::HOME);
        }
        else if (m_homeRequestCb)
        {
            m_homeRequestCb(forceLongfJump,modifiers);
        }
    }
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
template <typename T>
bool FlyweightListView_p<ItemT,OrderComparer,IdComparer>::itemOrdersEqual(const T& l, const T& r) const
{
    return !m_orderComparer(l,r) && !m_orderComparer(r,l);
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
bool FlyweightListView_p<ItemT,OrderComparer,IdComparer>::itemOrdersEqual(const ItemT* l, const ItemT* r) const
{
    if (l==nullptr || r==nullptr)
    {
        return false;
    }

    return itemOrdersEqual(l->sortValue(),r->sortValue());
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
bool FlyweightListView_p<ItemT,OrderComparer,IdComparer>::eachItem(typename ViewType::EachItemHandler handler)
{
    auto& order=itemOrder();
    for (auto&& it : order)
    {
        auto ok=handler(&it);
        if (!ok)
        {
            return false;
        }
    }
    return true;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
bool FlyweightListView_p<ItemT,OrderComparer,IdComparer>::rEachItem(typename ViewType::EachItemHandler handler)
{
    auto& order=itemOrder();
    for (auto it=order.rbegin(); it!=order.rend(); ++it)
    {
        auto ok=handler(&(*it));
        if (!ok)
        {
            return false;
        }
    }
    return true;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::setItemsAlignment(FlyweightListViewAlignment value) noexcept
{
    m_itemsAlignment=value;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
FlyweightListViewAlignment FlyweightListView_p<ItemT,OrderComparer,IdComparer>::itemsAlignment() const noexcept
{
    return m_itemsAlignment;
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::setVerticalScrollBarPlaceHolder(bool enable)
{
    m_vbarHolder->setHoldPlace(enable);
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
bool FlyweightListView_p<ItemT,OrderComparer,IdComparer>::isVerticalScrollBarPlaceHolder() const
{
    return m_vbarHolder->isHoldPlace();
}

//--------------------------------------------------------------------------
template <typename ItemT, typename OrderComparer, typename IdComparer>
void FlyweightListView_p<ItemT,OrderComparer,IdComparer>::updateListAlignment()
{
    Qt::Alignment val;

    if (m_llist->orientation()==Qt::Horizontal)
    {
        switch(m_stick)
        {
            case(Direction::HOME):
                val=Qt::AlignLeft;
                break;

            case(Direction::END):
                val=Qt::AlignRight;
                break;

            default:
                break;
        }
    }
    else
    {
        switch(m_stick)
        {
            case(Direction::HOME):
                val=Qt::AlignTop;
                break;

            case(Direction::END):
                val=Qt::AlignBottom;
                break;

            default:
                break;
        }
    }

    m_llist->setAlignment(val);
}

//--------------------------------------------------------------------------

} // namespace detail

//--------------------------------------------------------------------------

#ifdef _MSC_VER

#pragma warning(pop) // size_t to int warnings

#endif

UISE_DESKTOP_NAMESPACE_END

#endif // UISE_DESKTOP_FLYWEIGHTLISTVIEW_P_IPP
