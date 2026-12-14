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

/** @file uise/test/flyweightlistview/testfwlvloaditems.cpp
*
*  Test loading items into FlyweightListView.
*
*/

/****************************************************************************/

#include <map>
#include <memory>

#include <QPointer>

#include <boost/test/unit_test.hpp>

#include <uise/test/uise-testthread.hpp>

#include <uise/desktop/utils/singleshottimer.hpp>
#include <uise/desktop/utils/destroywidget.hpp>

#include "fwlvtestwidget.hpp"
#include "fwlvtestcontext.hpp"

using namespace UISE_DESKTOP_NAMESPACE;
using namespace UISE_TEST_NAMESPACE;

BOOST_AUTO_TEST_SUITE(TestFlyWeightListView)

namespace {

void checkLoadItems(FwlvTestContext* ctx, bool clear);

void checkClearItems(FwlvTestContext* ctx)
{
    ctx->testWidget->pimpl->clearButton->click();

    QTimer::singleShot(FwlvTestContext::PlayStepPeriod,ctx->mainWindow,
    [ctx]()
    {
        checkLoadItems(ctx,false);
    });
}

void checkLoadItems(FwlvTestContext* ctx, bool clear)
{
    UISE_TEST_CHECK(!ctx->view->horizontalScrollBar()->isVisible());
    UISE_TEST_CHECK(!ctx->view->verticalScrollBar()->isVisible());
    UISE_TEST_CHECK_EQUAL(ctx->view->itemCount(),0);
    UISE_TEST_CHECK_EQUAL(ctx->view->visibleItemCount(),0);
    const auto* firstItem=ctx->view->firstItem();
    UISE_TEST_CHECK(firstItem==nullptr);
    const auto* firstViewportItem=ctx->view->firstViewportItem();
    UISE_TEST_CHECK(firstViewportItem==nullptr);
    const auto* lastItem=ctx->view->lastItem();
    UISE_TEST_CHECK(lastItem==nullptr);
    const auto* lastViewportItem=ctx->view->lastViewportItem();
    UISE_TEST_CHECK(lastViewportItem==nullptr);

    ctx->testWidget->loadItems();

    ctx->fillExpectedAfterLoad();
    ctx->expectedVisibleScrollBar=false;
    ctx->expectedItemCount=ctx->testWidget->initialItemCount;
    ctx->fillExpectedIds(ctx->testWidget->pimpl->items.begin()->second,
                         ctx->testWidget->pimpl->items.rbegin()->second);
    BOOST_TEST_CONTEXT("Immediately after load") {ctx->doChecks();}

    QTimer::singleShot(FwlvTestContext::PlayStepPeriod,ctx->mainWindow,
    [ctx,clear]()
    {
        ctx->fillExpectedAfterLoad();
        BOOST_TEST_CONTEXT("After load with delay") {ctx->doChecks();}

        if (clear)
        {
            checkClearItems(ctx);
        }
        else
        {
            ctx->endTestCase();
        }
    });
}

}

BOOST_AUTO_TEST_CASE(TestLoadItems)
{
    auto handler=[](FwlvTestContext* ctx)
    {
        checkLoadItems(ctx,true);
    };
    FwlvTestContext::execAllModes(handler);
}

// Content shorter than the viewport with stick==END is the one configuration where scrollTo()
// parks the list at a POSITIVE offset (bottom-aligned, empty space before it). viewportBegin()
// used to name a point above the list there, so firstViewportItem() was null for the life of the
// view and visibleItemCount() stayed 0 even though every item was on screen.
// Non-flyweight mode on purpose: FwlvTestWidget::loadItems() sets the sort-value bounds BEFORE
// view->loadItems(), whose internal clear() wipes them, so with flyweight on prefetch would
// refill the view and the under-filled state would never materialise.
BOOST_AUTO_TEST_CASE(TestLoadUnderfilledStickEnd)
{
    auto handler=[](FwlvTestContext* ctx)
    {
        constexpr size_t underfilledCount=2;
        ctx->testWidget->initialItemCount=underfilledCount;
        ctx->testWidget->loadItems();

        QTimer::singleShot(FwlvTestContext::PlayStepPeriod,ctx->mainWindow,
        [ctx,underfilledCount]()
        {
            UISE_TEST_CHECK(!ctx->view->horizontalScrollBar()->isVisible());
            UISE_TEST_CHECK(!ctx->view->verticalScrollBar()->isVisible());
            UISE_TEST_CHECK_EQUAL(ctx->view->itemCount(),underfilledCount);

            const auto* firstItem=ctx->view->firstItem();
            const auto* lastItem=ctx->view->lastItem();
            const auto* firstViewportItem=ctx->view->firstViewportItem();
            const auto* lastViewportItem=ctx->view->lastViewportItem();
            UISE_TEST_REQUIRE(firstItem!=nullptr);
            UISE_TEST_REQUIRE(lastItem!=nullptr);

            // The regression assertion.
            UISE_TEST_REQUIRE(firstViewportItem!=nullptr);
            UISE_TEST_REQUIRE(lastViewportItem!=nullptr);

            // Everything is on screen, so the viewport spans the whole list.
            UISE_TEST_CHECK(firstViewportItem==firstItem);
            UISE_TEST_CHECK(lastViewportItem==lastItem);
            UISE_TEST_CHECK_EQUAL(ctx->view->visibleItemCount(),underfilledCount);

            ctx->endTestCase();
        });
    };

    UISE_TEST_CONTEXT("VerticalStickEndNoFlyweight") {FwlvTestContext::execSingleMode(handler,Qt::Vertical,Direction::END,false);}
    UISE_TEST_CONTEXT("HorizontalStickEndNoFlyweight") {FwlvTestContext::execSingleMode(handler,Qt::Horizontal,Direction::END,false);}
}

// A batch that names an id twice: the last item wins, the other widget is dropped, and whoever
// tracks the items by the insert/remove callbacks holds no pointer to a deleted widget.
BOOST_AUTO_TEST_CASE(TestInsertDuplicateIdsInBatch)
{
    auto handler=[](FwlvTestContext* ctx)
    {
        auto tracked=std::make_shared<std::map<size_t,QPointer<QWidget>>>();
        ctx->view->setInsertItemCb(
            [tracked](const HelloWorldItemWrapper* item)
            {
                (*tracked)[item->id()]=item->widget();
            }
        );
        ctx->view->setRemoveItemCb(
            [tracked](auto* widget)
            {
                for (auto it=tracked->begin();it!=tracked->end();++it)
                {
                    if (it->second.data()==widget)
                    {
                        tracked->erase(it);
                        break;
                    }
                }
            }
        );

        QPointer<HelloWorldItem> first=new HelloWorldItem(0,1);
        QPointer<HelloWorldItem> other=new HelloWorldItem(1,2);
        QPointer<HelloWorldItem> last=new HelloWorldItem(2,1);
        ctx->view->loadItems({HelloWorldItemWrapper(first.data()),
                              HelloWorldItemWrapper(other.data()),
                              HelloWorldItemWrapper(last.data())});

        QTimer::singleShot(FwlvTestContext::PlayStepPeriod,ctx->mainWindow,
        [ctx,tracked,first,other,last]()
        {
            UISE_TEST_CHECK_EQUAL(ctx->view->itemCount(),2);
            UISE_TEST_CHECK(first.isNull());
            UISE_TEST_REQUIRE(!other.isNull());
            UISE_TEST_REQUIRE(!last.isNull());
            UISE_TEST_CHECK_EQUAL(tracked->size(),2);
            UISE_TEST_CHECK((*tracked)[1].data()==last.data());
            UISE_TEST_CHECK((*tracked)[2].data()==other.data());

            // the same again over an item that is already in the view
            QPointer<HelloWorldItem> replacement=new HelloWorldItem(2,1);
            ctx->view->insertContinuousItems({HelloWorldItemWrapper(last.data()),
                                              HelloWorldItemWrapper(replacement.data())});

            QTimer::singleShot(FwlvTestContext::PlayStepPeriod,ctx->mainWindow,
            [ctx,tracked,last,replacement]()
            {
                UISE_TEST_CHECK_EQUAL(ctx->view->itemCount(),2);
                UISE_TEST_CHECK(last.isNull());
                UISE_TEST_REQUIRE(!replacement.isNull());
                UISE_TEST_CHECK_EQUAL(tracked->size(),2);
                UISE_TEST_CHECK((*tracked)[1].data()==replacement.data());

                ctx->endTestCase();
            });
        });
    };

    FwlvTestContext::execSingleMode(handler,Qt::Vertical,Direction::END,false);
}

BOOST_AUTO_TEST_SUITE_END()
