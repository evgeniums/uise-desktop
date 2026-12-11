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

/** @file uise/desktop/src/chatgeometryprobe.cpp
*
*  Checks a chat message bubble for content that it clips, and describes a widget tree.
*
*/

/****************************************************************************/

#include <QWidget>
#include <QLayout>
#include <QAbstractScrollArea>
#include <QTextEdit>
#include <QTextDocument>

#include <uise/desktop/utils/chatgeometryprobe.hpp>

UISE_DESKTOP_NAMESPACE_BEGIN

namespace {

QString widgetName(const QWidget* w)
{
    auto name=QString::fromLatin1(w->metaObject()->className());
    if (!w->objectName().isEmpty())
    {
        name+=QStringLiteral("#")+w->objectName();
    }
    return name;
}

QString sizeText(const QSize& s)
{
    return QStringLiteral("%1x%2").arg(s.width()).arg(s.height());
}

bool hasShownChildWidget(const QWidget* w)
{
    for (auto* obj : w->children())
    {
        auto* child=qobject_cast<const QWidget*>(obj);
        if (child!=nullptr && !child->isWindow() && !child->isHidden())
        {
            return true;
        }
    }
    return false;
}

//! Height the document of a text edit needs, frame included; -1 for other widgets.
int textNeededHeight(const QWidget* w)
{
    auto* edit=qobject_cast<const QTextEdit*>(w);
    if (edit==nullptr || edit->document()==nullptr)
    {
        return -1;
    }
    return static_cast<int>(edit->document()->size().height())+2*edit->frameWidth();
}

QString checkOne(const QWidget* bubble, const QWidget* w, int tolerance)
{
    // Mapped to the bubble: an intermediate frame may itself be taller than the bubble, so the
    // widget is compared with the edge that actually clips it.
    const auto top=w->mapTo(bubble,QPoint(0,0)).y();
    const auto bottom=top+w->height()-1;
    if (bottom>bubble->rect().bottom()+tolerance)
    {
        return QStringLiteral("content-out: %1 bottom %2 > bubble %3")
            .arg(widgetName(w)).arg(bottom).arg(bubble->rect().bottom());
    }

    auto textHeight=textNeededHeight(w);
    if (textHeight>=0)
    {
        if (w->height()+tolerance<textHeight && textHeight<=w->maximumHeight())
        {
            return QStringLiteral("text-squeezed: %1 height %2 < document %3")
                .arg(widgetName(w)).arg(w->height()).arg(textHeight);
        }
        return QString{};
    }

    if (w->layout()==nullptr && !hasShownChildWidget(w)
        && w->sizePolicy().verticalPolicy()!=QSizePolicy::Ignored)
    {
        const auto need=w->hasHeightForWidth() ? w->heightForWidth(w->width()) : w->minimumSizeHint().height();
        if (need>0 && need<=w->maximumHeight() && w->height()+tolerance<need)
        {
            return QStringLiteral("leaf-squeezed: %1 height %2 < needed %3")
                .arg(widgetName(w)).arg(w->height()).arg(need);
        }
    }

    return QString{};
}

QString scan(const QWidget* bubble, const QWidget* parent, const QWidget* skip, int tolerance)
{
    for (auto* obj : parent->children())
    {
        auto* child=qobject_cast<const QWidget*>(obj);
        if (child==nullptr || child==skip || child->isWindow() || child->isHidden())
        {
            continue;
        }

        auto found=checkOne(bubble,child,tolerance);
        if (!found.isEmpty())
        {
            return found;
        }

        // A scroll area's viewport and scroll bars are its own business: a text edit was checked
        // against its document above, other scroll areas may scroll on purpose.
        if (qobject_cast<const QAbstractScrollArea*>(child)!=nullptr)
        {
            continue;
        }

        found=scan(bubble,child,skip,tolerance);
        if (!found.isEmpty())
        {
            return found;
        }
    }
    return QString{};
}

void describe(const QWidget* w, int depth, int maxDepth, QString& out)
{
    QString line(depth*2,QLatin1Char(' '));
    line+=widgetName(w);
    if (w->isHidden())
    {
        line+=QStringLiteral(" hidden");
    }
    const auto g=w->geometry();
    line+=QStringLiteral(" geom=%1,%2 %3 hint=%4 min=%5")
              .arg(g.x()).arg(g.y()).arg(sizeText(g.size()))
              .arg(sizeText(w->sizeHint()))
              .arg(sizeText(w->minimumSizeHint()));
    if (w->minimumHeight()>0 || w->maximumHeight()<QWIDGETSIZE_MAX)
    {
        line+=QStringLiteral(" hrange=%1..%2").arg(w->minimumHeight()).arg(w->maximumHeight());
    }
    if (w->hasHeightForWidth())
    {
        line+=QStringLiteral(" hfw=%1").arg(w->heightForWidth(w->width()));
    }
    if (auto* l=w->layout())
    {
        line+=QStringLiteral(" layout(hint=%1 min=%2)")
                  .arg(sizeText(l->sizeHint()))
                  .arg(sizeText(l->minimumSize()));
    }
    auto textHeight=textNeededHeight(w);
    if (textHeight>=0)
    {
        line+=QStringLiteral(" doc=%1").arg(textHeight);
    }
    auto* parent=w->parentWidget();
    if (parent!=nullptr && !w->isWindow() && !w->isHidden())
    {
        if (g.bottom()>parent->rect().bottom() || g.right()>parent->rect().right())
        {
            line+=QStringLiteral(" OUT");
        }
    }
    out+=line;
    out+=QLatin1Char('\n');

    if (w->isHidden() || depth>=maxDepth || qobject_cast<const QAbstractScrollArea*>(w)!=nullptr)
    {
        return;
    }
    for (auto* obj : w->children())
    {
        auto* child=qobject_cast<const QWidget*>(obj);
        if (child!=nullptr && !child->isWindow())
        {
            describe(child,depth+1,maxDepth,out);
        }
    }
}

} // anonymous namespace

//--------------------------------------------------------------------------

QString findClippedContent(const QWidget* bubble, const QWidget* skip, int tolerance)
{
    if (bubble==nullptr || bubble->isHidden())
    {
        return QString{};
    }
    return scan(bubble,bubble,skip,tolerance);
}

//--------------------------------------------------------------------------

QString describeWidgetTree(const QWidget* root, int maxDepth)
{
    QString out;
    if (root!=nullptr)
    {
        describe(root,0,maxDepth,out);
    }
    return out;
}

//--------------------------------------------------------------------------

UISE_DESKTOP_NAMESPACE_END
