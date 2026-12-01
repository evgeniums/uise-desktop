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

/** @file uise/desktop/avatarbutton.hpp
*
*  Declares AvatarButton.
*
*/

/****************************************************************************/

#ifndef UISE_DESKTOP_AVATARBUTTON_HPP
#define UISE_DESKTOP_AVATARBUTTON_HPP

#include <QFrame>

#include <uise/desktop/uisedesktop.hpp>
#include <uise/desktop/utils/layout.hpp>
#include <uise/desktop/svgicon.hpp>
#include <uise/desktop/utils/withpathandsize.hpp>

class QLabel;

// Written as the literal namespace, not the UISE_DESKTOP_NAMESPACE_BEGIN macro: lupdate cannot expand a macro-opened
// namespace, so it records tr() calls in this file under an unqualified context that does not
// match what moc (a real preprocessor) resolves at runtime -- translations for every string here
// would silently stay in English. Do not revert to the macro form. See task-localization-framework.md.
namespace uise {

class RoundedImage;
class AvatarWidget;
class AvatarSource;
class RippleOverlay;

class UISE_DESKTOP_EXPORT AvatarButton : public QFrame
{
    Q_OBJECT

    public:
    
        AvatarButton(QWidget* parent=nullptr);

        AvatarButton(std::shared_ptr<SvgIcon> icon, QWidget* parent=nullptr);

        void setParentHovered(bool enable);

        bool isParentHovered() const noexcept
        {
            return m_parentHovered;
        }

        bool isChecked() const noexcept
        {
            return m_checked;
        }

        void setCheckable(bool enable) noexcept;

        bool isCheckable() const noexcept
        {
            return m_checkable;
        }

        void setText(const QString& text);
        QString text() const;

        //! The label setText() writes to.
        QLabel* textLabel() const noexcept
        {
            return m_text;
        }

        void setTailSvgIcon(std::shared_ptr<SvgIcon> icon);
        std::shared_ptr<SvgIcon> tailSvgIcon() const;

        void setAvatarPath(WithPath path);
        const WithPath& avatarPath() const noexcept;

        void setAvatarSource(std::shared_ptr<AvatarSource> avatarSource);
        std::shared_ptr<AvatarSource> avatarSource() const;

        AvatarWidget* avatar() const
        {
            return m_avatar;
        }

        void setAvatarOnly(bool enable);
        bool isAvatarOnly() const
        {
            return m_avatarOnly;
        }

        /** @brief The click-ripple overlay installed on this button, see RippleOverlay. */
        RippleOverlay* rippleOverlay() const noexcept
        {
            return m_ripple;
        }

    signals:

        void clicked();
        void toggled(bool enable);
        void hovered(bool enable);

    public slots:

        void click();

        void toggle();

        void setChecked(bool enable);

    protected:

        void enterEvent(QEnterEvent* event) override;
        void leaveEvent(QEvent* event) override;

        void mousePressEvent(QMouseEvent* event) override;
        void mouseReleaseEvent(QMouseEvent* event) override;

    private:

        void setHovered(bool enable);

        QBoxLayout* m_layout;
        AvatarWidget* m_avatar;
        RoundedImage* m_tailIcon;
        QLabel* m_text;
        bool m_avatarOnly;

        bool m_parentHovered;
        bool m_checked;
        bool m_checkable;
        bool m_pressed=false;

        RippleOverlay* m_ripple=nullptr;
};

}

#endif // UISE_DESKTOP_AVATARBUTTON_HPP
