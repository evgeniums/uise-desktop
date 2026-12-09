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

/** @file uise/desktop/detail/flyweightlistview_p.hpp
*
*  Contains declaration of FlyweightListView_p.
*
*/

/****************************************************************************/

#ifndef UISE_DESKTOP_FLYWEIGHTLISTVIEW_P_HPP
#define UISE_DESKTOP_FLYWEIGHTLISTVIEW_P_HPP

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>
#include <functional>
#include <iostream>
#include <optional>

#include <boost/multi_index_container.hpp>
#include <boost/multi_index/ordered_index.hpp>
#include <boost/multi_index/mem_fun.hpp>

#include <QDebug>
#include <QScrollBar>
#include <QPointer>
#include <QEvent>
#include <QResizeEvent>

#include <uise/desktop/utils/pointerholder.hpp>
#include <uise/desktop/utils/layout.hpp>
#include <uise/desktop/utils/singleshottimer.hpp>
#include <uise/desktop/utils/frameticker.hpp>
#include <uise/desktop/utils/orientationinvariant.hpp>

#include <uise/desktop/scrollbarholder.hpp>
#include <uise/desktop/linkedlistview.hpp>
#include <uise/desktop/jumpedge.hpp>
#include <uise/desktop/flyweightlistview.hpp>
#include <uise/desktop/flyweightlistitem.hpp>

// Written as the literal namespace, not the UISE_DESKTOP_NAMESPACE_BEGIN macro: lupdate cannot expand a macro-opened
// namespace, so it records tr() calls in this file under an unqualified context that does not
// match what moc (a real preprocessor) resolves at runtime -- translations for every string here
// would silently stay in English. Do not revert to the macro form. See task-localization-framework.md.
namespace uise {

//--------------------------------------------------------------------------

namespace detail {

/**
 * @brief Check whether FlyweightListView_p invariant checking/diagnostic tracing is enabled.
 *
 * Gated by the UISE_FWLV_CHECK environment variable rather than a compile-time macro, so it
 * can be turned on for a single real-chat run without a rebuild -- originally to pin down the
 * trigger for whitemdesktop/todos/testing/todo-chat-messages-missing-after-insert.md, a bug only
 * ever seen against real chats, which it did (the setNextAuto() ordering defect in
 * LinkedListView_p::insertWidgets()). A matching, independent copy of this helper lives in
 * linkedlistview.cpp (same env var; that file has no dependency on this header).
 *
 * Kept rather than removed after that fix: this subsystem's failures are structural (a broken
 * chain or index/list divergence) and invisible until they surface as a rendering symptom much
 * later, so a cheap way to assert the invariant directly is worth retaining. Disabled cost is
 * one predictable branch on a function-local static.
 */
inline bool fwlvDebugEnabled() noexcept
{
    static const bool enabled=std::getenv("UISE_FWLV_CHECK")!=nullptr;
    return enabled;
}

/**
 * @brief Check whether per-frame tracing of the smooth following animation is enabled.
 *
 * Gated by the UISE_FWLV_SMOOTH_TRACE environment variable. Event-level smooth following
 * diagnostics (start/cancel/finish) are under fwlvDebugEnabled(); this one is separate because
 * it prints on every animation frame.
 */
inline bool fwlvSmoothTraceEnabled() noexcept
{
    static const bool enabled=std::getenv("UISE_FWLV_SMOOTH_TRACE")!=nullptr;
    return enabled;
}

/**
 * @brief Check whether smooth following is force-disabled with the UISE_FWLV_NO_SMOOTH environment variable.
 *
 * A runtime kill switch for A/B comparison against the instant behaviour.
 */
inline bool fwlvSmoothKilled() noexcept
{
    static const bool killed=std::getenv("UISE_FWLV_NO_SMOOTH")!=nullptr;
    return killed;
}

class UISE_DESKTOP_EXPORT FlyweightListView_q : public QObject
{
    Q_OBJECT

    public:

        void setListResizeHandler(std::function<void ()>&& handler)
        {
            listResizeHandler=std::move(handler);
        }

    protected:

        bool eventFilter(QObject *watched, QEvent *event) override
        {
            if (watched!=this)
            {
                switch (event->type())
                {
                    case QEvent::Resize: [[fallthrough]];
                    case QEvent::Show: [[fallthrough]];
                    case QEvent::Hide:
                    {
                        if (listResizeHandler)
                        {
                            listResizeHandler();
                        }
                    }
                        break;

                    default:
                        break;
                }
            }
            return false;
        }

    private:

        std::function<void ()> listResizeHandler;
};

template <typename ItemT, typename OrderComparer, typename IdComparer>
class FlyweightListView_p : public OrientationInvariant
{
    public:

        constexpr static const char* LastWidgetPosProperty="uise_dt_FlyweightListItemPos";
        using ViewType=FlyweightListView<ItemT,OrderComparer,IdComparer>;

        FlyweightListView_p(
            ViewType* view,
            size_t prefetchItemWindowHint,
            OrderComparer orderComparer,
            IdComparer idComparer
        );

        ~FlyweightListView_p();

        void resetCallbacks();

        void setupUi();

        void beginUpdate();

        void endUpdate();

        void configureWidget(const ItemT* item);

        size_t prefetchItemWindow() noexcept;

        size_t autoPrefetchCount() noexcept;

        size_t maxHiddenItemsBeyondEdge() noexcept;

        size_t prefetchThreshold() noexcept;

        size_t itemsCount() const noexcept;

        size_t visibleCount() const noexcept;

        void insertItem(const ItemT& item, bool adjustMinMax=true);
        QWidget* insertItemToContainer(const ItemT& item, bool findAfterWidget=true);

        void reorderItem(const ItemT& item, bool adjustMinMax=true);

        void setFlyweightEnabled(bool enable) noexcept;

        bool isFlyweightEnabled() const noexcept;

        void insertContinuousItems(const std::vector<ItemT>& items);

        void clear(bool onDestroy=false);

        void scrollToEdge(Direction direction);

        void setFollowLimit(const typename ItemT::IdType &id);
        void clearFollowLimit();
        std::optional<typename ItemT::IdType> followLimit() const;
        void followStickEdge();
        bool isFollowingStickEdge() const;
        std::optional<int> followLimitViewPos() const;

        bool scrollToItem(const typename ItemT::IdType &id, int offset);
        std::optional<int> itemViewOffset(const typename ItemT::IdType &id) const;

        bool scrollToItemEdge(const typename ItemT::IdType &id, Direction direction);
        bool itemFitsViewport(const typename ItemT::IdType &id) const;
        bool ensureItemVisible(const typename ItemT::IdType &id, bool centerIfHidden);

        bool hasItem(const typename ItemT::IdType& id) const noexcept;
        const ItemT* item(const typename ItemT::IdType& id) const noexcept;
        const ItemT* firstItem() const noexcept;
        const ItemT* lastItem() const noexcept;

        // True when the owner has pinned the min marker and `first` (the list's first item) is
        // not past it, i.e. nothing more exists before the loaded window. The single source of
        // truth for checkItemCount()'s canFetchBefore, jumpToEdge() and reorderItem()'s
        // beginLoaded -- they must stay in lockstep.
        bool isBeginLoadedAt(const ItemT* first) const noexcept
        {
            return first!=nullptr && m_minSortValueSet && !m_orderComparer(m_minSortValue,first->sortValue());
        }

        // Mirror of isBeginLoadedAt(): true when the owner has set the max marker and `last` (the
        // list's last item) is not before it, i.e. nothing more exists after the loaded window.
        // The negation of checkItemCount()'s canFetchAfter; jumpToEdge(END) and the owner's
        // "may a live item be appended here" check must stay in lockstep with it.
        bool isEndLoadedAt(const ItemT* last) const noexcept
        {
            return last!=nullptr && m_maxSortValueSet && !m_orderComparer(last->sortValue(),m_maxSortValue);
        }

        bool isHorizontal() const noexcept override;

        void onListContentResized();

        void onViewportResized(QResizeEvent* event);
        void onResized();
        void onFirstShow();

        void keepCurrentConfiguration();

        const ItemT* itemAtPos(const QPoint& pos) const;
        QPoint viewportBegin() const;
        QPoint listEndInViewport() const;
        QPoint listEndInViewport(const QSize& oldSize) const;

        const ItemT* firstViewportItem() const;
        const ItemT* lastViewportItem() const;

        bool isAtBegin() const;
        bool isAtEnd() const;
        int endItemEdge() const;

        void checkItemCount();
        void informViewportUpdated();

        /**
         * @brief Diagnostic-only cross-check between the sort-order/id index and the linked
         *        list actually holding the item widgets.
         * @param op Short tag identifying the call site, printed with any violation found.
         *
         * No-op unless fwlvDebugEnabled(). Verifies that every item in the sort-order index
         * still has a live LinkedListViewItem (i.e. has not been silently orphaned -- see the
         * "insertWidgets() silently orphans the entire list" defect), that m_llist's current
         * main-axis size is not smaller than its own sizeHint() (a gap relayout()'s unbounded
         * packing can otherwise leave trailing items clipped past its edge -- present and
         * linked, but never drawn), and that walking the linked list front-to-back visits the
         * same widgets, in the same order, as iterating the sort-order index. A mismatch in the
         * last of these is the structural precondition for the checkItemCount() underflow
         * defect.
         *
         * Originally added as temporary instrumentation and KEPT deliberately: the length/order
         * check located the setNextAuto() ordering defect in LinkedListView_p::insertWidgets()
         * (see linkedlistview.cpp) in a single run, after two rounds of careful static reading
         * had missed it. Cost when disabled is one predictable branch on a function-local
         * static; the O(n^2) walk only runs with UISE_FWLV_CHECK set in the environment.
         */
        void checkInvariants(const char* op) const;

        /**
         * @brief Cheap, always-available structural check of the list.
         * @return False if part of the linked list is unreachable from its head (an orphaned
         *         chain: the items are indexed but never laid out or drawn), or m_llist is smaller
         *         on the main axis than its own sizeHint() (trailing items clipped past its edge).
         *
         * Checks 2 and 3 of checkInvariants() in an O(n) form with no output and no env gate, for
         * an owner that must decide whether the view can be trusted as it is, e.g. before
         * scrolling locally to an item it already holds instead of reloading.
         */
        bool isStructurallyConsistent() const;

        void scroll(int delta);

        void wheelEvent(QWheelEvent *event);
        void updatePageStep();

        void viewportUpdated();

        void scrollTo(const std::function<int (int, int, int)>& cb);

        //! `caller` is a short tag identifying the call site, printed with any CHAT-FWLV-DEBUG
        //! output -- temporary, added to distinguish endUpdate()'s own resize from the deferred
        //! onListContentResized()/widget-destroyed paths while chasing
        //! todo-chat-messages-missing-after-insert.md's sibling scroll-drift bug.
        void resizeList(const char* caller);

        /**
         * @brief Size of m_llist along the axis that does not match the orientation.
         *
         * Normally max(widest item's hint, viewport), so a wider item can be scrolled to. When the
         * scrollbar policy of that axis is Qt::ScrollBarAlwaysOff nothing can scroll there, so the
         * list is held to the viewport instead: otherwise one item with a wide hint (e.g. a
         * typing line asking for its full text width) widens every row past the viewport, and
         * whatever sits at a row's far edge ends up outside the visible area, unreachable.
         *
         * @param viewportOther Other-axis size of the viewport.
         * @param hintOther Other-axis size hint of m_llist.
         */
        int listOtherSize(int viewportOther, int hintOther) const noexcept;

        void clearWidget(typename ItemT::WidgetType* widget);
        void removeItem(ItemT* item);
        void removeItem(const typename ItemT::IdType& id);

        void setOrientation(Qt::Orientation orientation);

        void compensateSizeChange();
        void updateStickingPositions();

        const auto& itemOrder() const noexcept;
        auto& itemOrder() noexcept;
        const auto& itemIdx() const noexcept;
        auto& itemIdx() noexcept;

        void beginItemRangeChange() noexcept;
        void endItemRangeChange();

        void removeExtraItemsFromBegin(size_t count);
        void removeExtraItemsFromEnd(size_t count);

        void updateScrollBars();
        void applyScrollBarsTransitionNow();

        void setScrollBarsAutoHide(bool enable);
        bool isScrollBarsAutoHide() const;

        //! Holder of the scrollbar for the main (scrolling) axis -- m_vbarHolder for a vertical
        //! view, m_hbarHolder for a horizontal one.
        ScrollBarHolder* mainBarHolder() const noexcept;

        //! Holder of the scrollbar for the other axis -- the counterpart of mainBarHolder().
        ScrollBarHolder* otherBarHolder() const noexcept;

        //! Clamps m_llist's OTHER-axis position back into [view-size-list-size, 0] and moves it
        //! if it fell outside -- see the call sites and the definition for why this is needed.
        void clampOtherAxisPos();

        void onMainSbarChanged(int value);
        void onOtherSbarChanged(int value);

        void updateScrollBarOrientation();

        void setPrefetchScreensCount(double value);
        double prefetchScreensCount() const noexcept;

        void setPrefetchThresholdRatio(double value);
        double prefetchThresholdRatio() const noexcept;

        void setPrefetchItemCount(size_t value);
        void resetPrefetchItemCount();
        size_t prefetchItemCount() const noexcept;
        size_t prefetchItemCountAuto() noexcept;
        size_t prefetchItemCountEffective() noexcept;

        void setJumpEdgeControlEnabled(bool value);
        bool isJumpEdgeControlEnabled() const;

        void setJumpEdgeClickInterceptor(typename FlyweightListView<ItemT>::JumpEdgeClickInterceptor cb);
        void setJumpEdgeForceVisible(bool value);
        bool isJumpEdgeForceVisible() const;

        void updateJumpEdgeVisibility();
        void updateJumpEdgePosition();
        void updateJumpEdgeOrientation();

        void setJumpEdgeInvisibleItemCount(size_t value);
        size_t jumpEdgeInvisibleItemCount() const;

        void setJumpEdgeInvisibleSize(int value);
        void resetJumpEdgeInvisibleSize();
        int jumpEdgeInvisibleSize() const;
        int jumpEdgeInvisibleSizeAuto() const;
        int jumpEdgeInvisibleSizeEffective() const;

        JumpEdge* jumpEdgeControl() const
        {
            return m_jumpEdge;
        }

        void onJumpEdgeClicked();

        bool itemOrdersEqual(const ItemT* l, const ItemT* r) const;

        template <typename T>
        bool itemOrdersEqual(const T& l, const T& r) const;

        void jumpToEdge(Direction direction, bool forceLongfJump=true, Qt::KeyboardModifiers modifiers={});

        bool eachItem(typename ViewType::EachItemHandler handler);
        bool rEachItem(typename ViewType::EachItemHandler handler);

        void setItemsAlignment(FlyweightListViewAlignment value) noexcept;
        FlyweightListViewAlignment itemsAlignment() const noexcept;

        void setVerticalScrollBarPlaceHolder(bool enable);
        bool isVerticalScrollBarPlaceHolder() const;

        void updateListAlignment();

        //
        // Smooth following of appended items, see FlyweightListView::setSmoothFollowEnabled().
        //
        // While m_smooth.active the view is animating towards its follow target. The distance
        // still to go ("lag") is always pos-target, where target is the position followStickEdge()
        // would scroll to: it is never tracked independently, so every other size change just
        // falls out of the anchoring in compensateSmoothFollow().
        //

        void setSmoothFollowEnabled(bool enable);

        //! Main-axis list position range, same as scrollTo() clamps to.
        std::pair<int,int> scrollRange() const;

        //! Main-axis list position at which the view follows the edge it sticks to.
        int followTargetPos() const;

        //! Maximum lag, one viewport.
        int smoothMaxLag() const;

        //! Whether smooth following may run at all right now.
        bool canAnimateSmoothFollow() const;

        //! Whether the insertion batch being closed appended items at the tail of a following view.
        bool isSmoothAppendEligible() const;

        //! Called by compensateSizeChange(), returns true if the list position was handled here.
        bool compensateSmoothFollow();

        void onSmoothFollowTick(int dtMs);

        //! Keep the offset from the follow target within [0,max] after the target moved on its own
        //! (viewport resize), or finish if it is gone.
        void clampSmoothLag();

        //! The scrollToEdge(END) of jumpToEdge(), that lets a running animation carry on to the end.
        void scrollToLocalEnd();

        //! Move to the follow target, stop the animation and refresh the viewport state.
        void finishSmoothFollow(const char* reason);

        //! Stop the animation where it is, without moving.
        void cancelSmoothFollow(const char* reason) noexcept;

        //! Remember the item and top edge compensateSmoothFollow() will anchor on.
        void captureSmoothAnchor(bool lastItemInsteadOfViewport);

        void onHidden();

    public:

        using OrderIdxFn=boost::multi_index::const_mem_fun<
                        ItemT,
                        typename ItemT::SortValueType,
                        &ItemT::sortValue
            >;
        using IdIdxFn=boost::multi_index::const_mem_fun<
                        ItemT,
                        typename ItemT::IdType,
                        &ItemT::id
            >;

        using ItemsContainer=boost::multi_index::multi_index_container
            <
                ItemT,
                boost::multi_index::indexed_by<
                    boost::multi_index::ordered_non_unique<
                                    OrderIdxFn,
                                    OrderComparer
                    >,
                    boost::multi_index::ordered_unique<
                                    IdIdxFn,
                                    IdComparer
                    >
                >
            >;

        FlyweightListView<ItemT,OrderComparer,IdComparer>* m_obj;
        ScrollBarHolder* m_vbarHolder;
        ScrollBarHolder* m_hbarHolder;
        QScrollBar* m_vbar;
        QScrollBar* m_hbar;

        QFrame* m_view;
        size_t m_prefetchItemWindow;
        size_t m_prefetchItemWindowHint;

        typename FlyweightListView<ItemT>::RequestItemsCb m_requestItemsCb;
        typename FlyweightListView<ItemT>::ItemRangeCb m_viewportChangedCb;
        typename FlyweightListView<ItemT>::ItemRangeCb m_itemRangeChangedCb;
        typename FlyweightListView<ItemT>::ScrollCb m_userScrolledCb;

        typename FlyweightListView<ItemT>::RequestJumpCb m_homeRequestCb;
        typename FlyweightListView<ItemT>::RequestJumpCb m_endRequestCb;

        typename FlyweightListView<ItemT>::InsertItemCb m_insertItemCb;
        typename FlyweightListView<ItemT>::RemoveItemCb m_removeItemCb;

        LinkedListView* m_llist;

        FlyweightListView_q m_qobjectHelper;

        bool m_enableFlyweight;
        Direction m_stick;

        QSize m_listSize;
        QSize m_viewSize;

        typename ItemT::IdType m_firstViewportItemID;
        typename ItemT::SortValueType m_firstViewportSortValue;
        typename ItemT::IdType m_lastViewportItemID;
        typename ItemT::SortValueType m_lastViewportSortValue;
        bool m_atBegin;
        bool m_atEnd;
        std::optional<typename ItemT::IdType> m_followLimitId;
        bool m_atFollowLimit=false;
        int m_firstWidgetPos;
        int m_lastWidgetEdge;
        struct SmoothFollow
        {
            bool enabled=false;
            bool active=false;
            //! Set by jumpToEdge(END) while active: head for the very end, ignoring the follow limit.
            bool toTrueEnd=false;
            double lag=0;
            int durationMs=0;
        };
        SmoothFollow m_smooth;
        FrameTicker m_smoothTicker;

        // Insertion batch (beginUpdate()..endUpdate()) bookkeeping for isSmoothAppendEligible().
        std::optional<typename ItemT::IdType> m_batchPrevLastId;
        bool m_batchLiveInsert=false;
        bool m_batchBulk=false;

        // The item whose top edge compensateSmoothFollow() keeps fixed on screen, and that top
        // edge in m_llist coordinates, captured just before the geometry change it compensates:
        // at beginUpdate() (the last item when idle, the last viewport item when animating) and
        // again after every move while animating.
        std::optional<typename ItemT::IdType> m_smoothAnchorId;
        int m_smoothAnchorTop=0;

        const ItemT* m_firstItem;
        const ItemT* m_lastItem;

        size_t m_singleStep;
        size_t m_pageStep;
        size_t m_minPageStep;

        float m_wheelOffsetAccumulated;
        float m_wheelOffsetAccumulatedOther;

        bool m_ignoreUpdates;
        SingleShotTimer m_updateStickingPositionsTimer;
        SingleShotTimer m_resizeListTimer;
        SingleShotTimer m_checkItemCountTimer;

        bool m_cleared;

        typename ItemT::SortValueType m_maxSortValue;
        typename ItemT::SortValueType m_minSortValue;
        // Whether m_maxSortValue/m_minSortValue have actually been set by the owner (via
        // setMaxSortValue()/setMinSortValue()) rather than still holding ItemT::defaultSortValue().
        // Used to tell "no more data past this edge" from "we don't know yet" wherever these
        // markers are compared against an item -- see insertItem()/reorderItem()'s adjustMinMax
        // block and checkItemCount()'s canFetchBefore/canFetchAfter. Item-vs-item order still
        // goes entirely through m_orderComparer/OrderComparer, unaffected by these flags.
        bool m_maxSortValueSet;
        bool m_minSortValueSet;

        Qt::ScrollBarPolicy m_vbarPolicy;
        Qt::ScrollBarPolicy m_hbarPolicy;

        SingleShotTimer m_scrollBarsTimer;
        SingleShotTimer m_informViewportUpdateTimer;

        std::function<void (int)> m_vScrollCb;
        std::function<void (int)> m_hScrollCb;

        bool m_scrollWheelHorizontal;

        ItemsContainer m_items;
        OrderComparer m_orderComparer;

        double m_prefetchScreenCount;
        double m_prefetchThresholdRatio;
        double m_maxHiddenRatio;
        std::optional<size_t> m_prefetchItemCount;

        //! Remaining back-to-back prefetch batches armed by the last threshold crossing, one
        //! counter per edge: a single shared counter let a HOME trigger also fetch (and later
        //! trim) rows below the viewport.
        int m_currentBatchCountBefore;
        int m_currentBatchCountAfter;

        bool m_enableJumpEdgeControl;
        JumpEdge* m_jumpEdge;
        QSize m_jumpEdgeOffset;
        size_t m_jumpEdgeInvisibleItemCount;
        std::optional<int> m_jumpEdgeInvisibleSize;
        bool m_jumpEdgeForceVisible;
        typename FlyweightListView<ItemT>::JumpEdgeClickInterceptor m_jumpEdgeClickInterceptor;

        bool m_pendingViewportChangedInform;
        int m_lastInformedListPos;

        FlyweightListViewAlignment m_itemsAlignment;

        // Guards onFirstShow() so the deferred setupUi() singleShot(0) onResized() call (which
        // still fires normally, to catch resizes/reparents that happen before the first show)
        // is not duplicated by it.
        bool m_firstShowDone;

        // Reentrancy guard for applyScrollBarsTransitionNow(): its synchronous layout activation
        // resizes m_view, which re-enters viewportUpdated() via onViewportResized().
        bool m_applyingScrollBarsTransition;
};

} // namespace detail

//--------------------------------------------------------------------------

}

#endif // UISE_DESKTOP_FLYWEIGHTLISTVIEW_P_HPP
