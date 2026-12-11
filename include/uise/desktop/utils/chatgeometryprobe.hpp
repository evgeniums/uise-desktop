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

/** @file uise/desktop/utils/chatgeometryprobe.hpp
*
*  Checks a chat message bubble for content that it clips, and describes a widget tree with its
*  geometry and size hints for diagnostics.
*
*/

/****************************************************************************/

#ifndef UISE_DESKTOP_CHATGEOMETRYPROBE_HPP
#define UISE_DESKTOP_CHATGEOMETRYPROBE_HPP

#include <QString>

#include <uise/desktop/uisedesktop.hpp>

class QWidget;

UISE_DESKTOP_NAMESPACE_BEGIN

/**
 * @brief Find content that a bubble clips at the bottom.
 *
 * Looks at the actual geometry only, never at cached layout hints, so it also finds clipping when
 * every layer agrees with a stale hint. Reports the first of:
 *  - "content-out": a shown descendant reaches below the bubble's bottom edge;
 *  - "leaf-squeezed": a shown widget with no shown child widgets is shorter than it needs to be
 *    (its heightForWidth() or minimumSizeHint()), unless its own maximum height or an Ignored
 *    vertical policy allows that;
 *  - "text-squeezed": a text edit/browser shorter than its document.
 * The children of a scroll area other than a text edit are not looked into.
 *
 * @param bubble The bubble (message content) widget.
 * @param skip A descendant that may overhang on purpose (the time chip of a transparent bubble),
 *  or nullptr.
 * @param tolerance Pixels of difference that are ignored.
 * @return An empty string when nothing is clipped, otherwise one line naming the widget and the
 *  numbers.
 */
UISE_DESKTOP_EXPORT QString findClippedContent(const QWidget* bubble, const QWidget* skip=nullptr, int tolerance=1);

/**
 * @brief Describe a widget tree, one line per widget, indented by depth.
 *
 * Each line has the class and object name, whether the widget is hidden, its geometry, size hint
 * and minimum size hint, the layout's hints for a widget with a layout, the document height of a
 * text edit, and "OUT" when the widget reaches past its parent. Hidden widgets are listed but not
 * looked into.
 */
UISE_DESKTOP_EXPORT QString describeWidgetTree(const QWidget* root, int maxDepth=10);

UISE_DESKTOP_NAMESPACE_END

#endif // UISE_DESKTOP_CHATGEOMETRYPROBE_HPP
