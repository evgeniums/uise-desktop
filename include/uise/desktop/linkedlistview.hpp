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

/** @file uise/desktop/linkedlistview.hpp
*
*  Defines LinkedListView.
*
*/

/****************************************************************************/

#ifndef UISE_DESKTOP_LINKEDLISTVIEW_HPP
#define UISE_DESKTOP_LINKEDLISTVIEW_HPP

#include <memory>
#include <vector>

#include <QFrame>

#include <uise/desktop/uisedesktop.hpp>
#include <uise/desktop/utils/enums.hpp>
#include <uise/desktop/utils/destroywidget.hpp>

// Comparison switch: define this to build the original QBoxLayout-based
// implementation of LinkedListView instead of the manual-positioning one.
// Undefine (default) to build the current implementation. Must be defined
// consistently for linkedlistview.hpp and linkedlistview.cpp -- since the
// .cpp includes this header, toggling the line below is enough.
//#define UISE_DESKTOP_LINKEDLISTVIEW_LEGACY_LAYOUT

// Written as the literal namespace, not the UISE_DESKTOP_NAMESPACE_BEGIN macro: lupdate cannot expand a macro-opened
// namespace, so it records tr() calls in this file under an unqualified context that does not
// match what moc (a real preprocessor) resolves at runtime -- translations for every string here
// would silently stay in English. Do not revert to the macro form. See task-localization-framework.md.
namespace uise {

namespace detail
{
    class LinkedListView_p;
}

class UISE_DESKTOP_EXPORT LinkedListView : public QFrame
{
    Q_OBJECT

    public:

        using DropWidgetHandler=std::function<void (QWidget*)>;

        explicit LinkedListView(QWidget* parent=nullptr, Qt::Orientation orientation=Qt::Vertical);

        ~LinkedListView();
        LinkedListView(const LinkedListView&)=delete;
        LinkedListView& operator= (const LinkedListView&)=delete;
        LinkedListView(LinkedListView&&)=delete;
        LinkedListView& operator= (LinkedListView&&)=delete;

        void insertWidgetAfter(QWidget* newWidget, QWidget* existingWidget=nullptr);
        void insertWidgetBefore(QWidget* newWidget, QWidget* existingWidget=nullptr);

        void insertWidgetsAfter(const std::vector<QWidget*>& newWidgets, QWidget* existingWidget=nullptr);
        void insertWidgetsBefore(const std::vector<QWidget*>& newWidgets, QWidget* existingWidget=nullptr);

        void takeWidget(QObject* widget, bool destroyed=false);
        size_t widgetSeqPos(QObject* widget) const;
        QWidget* widgetAtSeqPos(size_t pos) const;

        /**
         * @brief Check if a widget is currently a live member of this list.
         * @param widget Widget to check.
         * @return True if the widget was inserted via insertWidget(s)After/Before and has not
         *         since been taken/removed.
         *
         * Used to validate an "insert after" anchor candidate before handing it to
         * insertWidgetAfter()/insertWidgetsAfter() -- a candidate captured earlier can already
         * have been taken out of the list by the time it is used (e.g. a batched insert whose
         * dedup-by-id step removes an existing item that happened to be the anchor).
         */
        bool containsWidget(QObject* widget) const;

        /**
         * @brief Count the items reachable from the head of the list by following next().
         * @param cap Stop counting at this many items.
         * @return Number of reachable items, at most cap.
         *
         * O(n), unlike walking with widgetAtSeqPos(). A count below the number of widgets the
         * owner inserted means part of the chain is orphaned: those widgets still hold their
         * item (containsWidget() says present) but are never laid out or drawn.
         */
        size_t reachableCount(size_t cap) const;

        /**
         * @brief Drop a widget that clear() did not reach.
         * @param widget Widget that was in the list before clear().
         * @param dropWidget Handler that drops the widget, as for clear().
         * @return True if the widget was a stray and has been dropped.
         *
         * clear() walks the list from its head, so the widgets of an orphaned part of the chain
         * keep their item and stay children of this view, hidden from layout but never dropped.
         * After clear() every widget it reached has lost its item, so one that still holds it
         * (containsWidget()) is such a stray: its item is cleared and it is dropped. Call only right
         * after clear(), with widgets the owner knows were in the list.
         */
        bool dropStrayWidget(QWidget* widget, const DropWidgetHandler& dropWidget=destroyWidget);

        void clear(const DropWidgetHandler& dropWidget=destroyWidget);

        Qt::Orientation orientation() const noexcept;
        void setOrientation(Qt::Orientation orientation);

        void setAlignment(Qt::Alignment alignment) noexcept;
        Qt::Alignment alignment() const noexcept;

#ifndef UISE_DESKTOP_LINKEDLISTVIEW_LEGACY_LAYOUT
        QSize sizeHint() const override;
        QSize minimumSizeHint() const override;

        /**
         * @brief Set a handler invoked synchronously when a posted QEvent::LayoutRequest/
         *        ContentsRectChange finds the content's main-axis extent has grown or shrunk
         *        since the last resizeList()-driven resize (e.g. an already-displayed item
         *        widget changed size in place, such as a reaction chip landing on a message
         *        bubble).
         *
         * Without this hook, event() below can only relayout() the (unchanged-size) container
         * around the new content extent -- items below the change visibly jump before the
         * owner's own deferred resize+compensate catches up one event-loop turn later. The
         * handler lets the owner (FlyweightListView_p::resizeList()) resize this view and
         * compensate the scroll position in the same turn, before this event's relayout() is
         * ever painted. See linkedlistview.cpp event() for the call site.
         */
        void setContentResizeHandler(std::function<void ()> handler);
#endif

    signals:

        void resized();

    protected:

        void resizeEvent(QResizeEvent* event) override;
#ifndef UISE_DESKTOP_LINKEDLISTVIEW_LEGACY_LAYOUT
        bool event(QEvent* event) override;
#endif

    private slots:

        void itemDestroyed(QObject* widget);

    private:

        std::unique_ptr<detail::LinkedListView_p> pimpl;

        friend class detail::LinkedListView_p;
};

}

#endif // UISE_DESKTOP_LINKEDLISTVIEW_HPP
