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

/** @file uise/desktop/src/revealbadge.cpp
*
*  Defines RevealBadge – a small sewn-on label with a protection icon and check rows.
*
*/

/****************************************************************************/

#include <algorithm>

#include <QPainter>
#include <QPen>
#include <QPaintEvent>

#include <uise/desktop/style.hpp>
#include <uise/desktop/utils/layout.hpp>
#include <uise/desktop/roundedimage.hpp>
#include <uise/desktop/label.hpp>
#include <uise/desktop/revealbadge.hpp>

// Written as the literal namespace, see the comment in revealbadge.hpp.
namespace uise {

namespace {

std::shared_ptr<SvgIcon> revealBadgeIcon(const QString& alias, QWidget* context)
{
    return Style::instance().svgIconLocator().icon(QString("RevealBadge::%1").arg(alias),context);
}

}

//==========================================================================

class RevealBadge_p
{
    public:

        RevealBadge_p()
            : stitchColor(),
              stitchInset(RevealBadge::DefaultStitchInset),
              stitchRadius(RevealBadge::DefaultStitchRadius)
        {}

        RoundedImage* icon=nullptr;
        QFrame* rows=nullptr;
        int rowCount=0;

        QColor stitchColor;
        int stitchInset;
        int stitchRadius;
};

//==========================================================================

RevealBadge::RevealBadge(QWidget* parent)
    : QFrame(parent),
      pimpl(std::make_unique<RevealBadge_p>())
{
    setObjectName("revealBadge");

    auto* layout=Layout::horizontal(this);
    layout->setAlignment(Qt::AlignVCenter);

    pimpl->icon=new RoundedImage(this);
    pimpl->icon->setObjectName("badgeIcon");
    pimpl->icon->setVisible(false);
    layout->addWidget(pimpl->icon,0,Qt::AlignVCenter);

    pimpl->rows=new QFrame(this);
    pimpl->rows->setObjectName("badgeRows");
    Layout::vertical(pimpl->rows);
    layout->addWidget(pimpl->rows,1,Qt::AlignVCenter);
}

//--------------------------------------------------------------------------

RevealBadge::~RevealBadge()
{
}

//--------------------------------------------------------------------------

void RevealBadge::setIcon(const QString& iconName)
{
    if (iconName.isEmpty())
    {
        pimpl->icon->setSvgIcon(std::shared_ptr<SvgIcon>{});
        pimpl->icon->setVisible(false);
        return;
    }

    pimpl->icon->setSvgIcon(revealBadgeIcon(iconName,this));
    pimpl->icon->setVisible(true);
}

//--------------------------------------------------------------------------

void RevealBadge::addCheckItem(const QString& text, const QString& iconName)
{
    auto* row=new QFrame(pimpl->rows);
    row->setObjectName("checkRow");
    auto* rowLayout=Layout::horizontal(row);
    rowLayout->setAlignment(Qt::AlignVCenter);

    auto* marker=new RoundedImage(row);
    marker->setObjectName("checkIcon");
    marker->setSvgIcon(revealBadgeIcon(iconName,this));
    rowLayout->addWidget(marker,0,Qt::AlignVCenter);

    auto* label=new Label(text,row);
    label->setObjectName("checkText");
    rowLayout->addWidget(label,1,Qt::AlignVCenter);

    pimpl->rows->layout()->addWidget(row);
    ++pimpl->rowCount;

    // Rows are created after the badge was polished, so push the QSS into them right away,
    // otherwise they would show up for one frame with default sizes.
    Style::repolishRecursive(row);
}

//--------------------------------------------------------------------------

void RevealBadge::clearCheckItems()
{
    auto children=pimpl->rows->findChildren<QFrame*>(QStringLiteral("checkRow"),Qt::FindDirectChildrenOnly);
    for (auto* child : children)
    {
        pimpl->rows->layout()->removeWidget(child);
        child->hide();
        child->deleteLater();
    }
    pimpl->rowCount=0;
}

//--------------------------------------------------------------------------

bool RevealBadge::isEmpty() const noexcept
{
    return pimpl->rowCount==0 && !pimpl->icon->isVisibleTo(this);
}

//--------------------------------------------------------------------------

int RevealBadge::checkItemCount() const noexcept
{
    return pimpl->rowCount;
}

//--------------------------------------------------------------------------

QRect RevealBadge::iconRect() const
{
    if (!pimpl->icon->isVisibleTo(this))
    {
        return QRect{};
    }
    return QRect{pimpl->icon->mapTo(this,QPoint{0,0}),pimpl->icon->size()};
}

//--------------------------------------------------------------------------

QList<QRect> RevealBadge::checkRowRects() const
{
    QList<QRect> rects;
    auto* layout=pimpl->rows->layout();
    for (int i=0;i<layout->count();i++)
    {
        auto* row=layout->itemAt(i)->widget();
        if (row!=nullptr && row->isVisibleTo(this))
        {
            rects.append(QRect{row->mapTo(this,QPoint{0,0}),row->size()});
        }
    }
    return rects;
}

//--------------------------------------------------------------------------

QList<QRect> RevealBadge::checkIconRects() const
{
    QList<QRect> rects;
    auto* layout=pimpl->rows->layout();
    for (int i=0;i<layout->count();i++)
    {
        auto* row=layout->itemAt(i)->widget();
        if (row==nullptr || !row->isVisibleTo(this))
        {
            continue;
        }
        auto* marker=row->findChild<QWidget*>(QStringLiteral("checkIcon"),Qt::FindDirectChildrenOnly);
        if (marker!=nullptr)
        {
            rects.append(QRect{marker->mapTo(this,QPoint{0,0}),marker->size()});
        }
    }
    return rects;
}

//--------------------------------------------------------------------------

QColor RevealBadge::stitchColor() const
{
    return pimpl->stitchColor;
}

//--------------------------------------------------------------------------

void RevealBadge::setStitchColor(const QColor& color)
{
    pimpl->stitchColor=color;
    update();
}

//--------------------------------------------------------------------------

int RevealBadge::stitchInset() const noexcept
{
    return pimpl->stitchInset;
}

//--------------------------------------------------------------------------

void RevealBadge::setStitchInset(int value)
{
    pimpl->stitchInset=value;
    update();
}

//--------------------------------------------------------------------------

int RevealBadge::stitchRadius() const noexcept
{
    return pimpl->stitchRadius;
}

//--------------------------------------------------------------------------

void RevealBadge::setStitchRadius(int value)
{
    pimpl->stitchRadius=value;
    update();
}

//--------------------------------------------------------------------------

void RevealBadge::paintEvent(QPaintEvent* event)
{
    // Background and border from QSS first.
    QFrame::paintEvent(event);

    if (!pimpl->stitchColor.isValid() || pimpl->stitchColor.alpha()==0 || pimpl->stitchInset<0)
    {
        return;
    }

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing,true);

    QPen pen(pimpl->stitchColor);
    pen.setWidthF(1.0);
    pen.setStyle(Qt::CustomDashLine);
    pen.setDashPattern({3.0,3.0});
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);

    const double inset=static_cast<double>(pimpl->stitchInset)+0.5;
    const QRectF r=QRectF(rect()).adjusted(inset,inset,-inset,-inset);
    if (r.width()>0 && r.height()>0)
    {
        const double radius=std::max(0.0,static_cast<double>(pimpl->stitchRadius));
        painter.drawRoundedRect(r,radius,radius);
    }
}

//--------------------------------------------------------------------------

} // namespace uise
