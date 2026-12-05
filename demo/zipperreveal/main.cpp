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

/** @file demo/zipperreveal/main.cpp
*
*  Demo application of ZipperReveal and RevealBadge.
*
*/

/****************************************************************************/

#include <QApplication>
#include <QComboBox>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QPushButton>
#include <QSpinBox>
#include <QTimer>

#include <uise/desktop/revealbadge.hpp>
#include <uise/desktop/style.hpp>
#include <uise/desktop/utils/layout.hpp>
#include <uise/desktop/zipperreveal.hpp>

using namespace UISE_DESKTOP_NAMESPACE;

namespace {

enum class Protection : int
{
    EndToEnd,
    EndToEndOnDevice,
    None
};

// What the real chat page does: a badge only for a protected chat, a plain zipper otherwise.
RevealBadge* makeBadge(Protection protection)
{
    if (protection==Protection::None)
    {
        return nullptr;
    }

    auto* badge=new RevealBadge();
    badge->setIcon(QStringLiteral("shieldLock"));
    badge->addCheckItem(QStringLiteral("End-to-end encrypted"));
    if (protection==Protection::EndToEndOnDevice)
    {
        badge->addCheckItem(QStringLiteral("Kept on this device only"));
    }
    return badge;
}

QLabel* makeBubble(const QString& text, bool mine, QWidget* parent)
{
    auto* bubble=new QLabel(text,parent);
    bubble->setWordWrap(true);
    bubble->setMaximumWidth(380);
    bubble->setStyleSheet(QStringLiteral(
        "QLabel { background-color: %1; color: %2; border-radius: 10px; padding: 8px 12px; }")
            .arg(mine ? QStringLiteral("#2B6CB0") : QStringLiteral("#8A8F99"))
            .arg(QStringLiteral("#FFFFFF")));
    return bubble;
}

}

//--------------------------------------------------------------------------

int main(int argc, char *argv[])
{
    QApplication app(argc,argv);

    Style::instance().applyStyleSheet();

    // Style starts in StyleSheetMode::Auto (OS-detected). Lock that in as an explicit mode right
    // away, so the theme toggle below always flips on its first click.
    Style::instance().setStyleSheetMode(
        Style::instance().isDarkTheme() ? Style::StyleSheetMode::Dark : Style::StyleSheetMode::Light
    );

    QMainWindow w;

    auto* central=new QFrame();
    auto* rootLayout=Layout::vertical(central,false);
    rootLayout->setContentsMargins(12,12,12,12);
    rootLayout->setSpacing(8);

    auto* introLabel=new QLabel(QStringLiteral(
        "Press \"Open chat\": the messages area is covered by a closed zipper while a fake load runs, "
        "then the zipper opens from the bottom up. The header and the composer stay usable the whole time."));
    introLabel->setWordWrap(true);
    rootLayout->addWidget(introLabel);

    // --- the mock chat page: header, messages area (covered by the zipper), composer ---

    auto* chatPage=new QFrame();
    chatPage->setObjectName("chatPage");
    chatPage->setMinimumHeight(520);
    chatPage->setStyleSheet(QStringLiteral(
        "QFrame#chatPage { border: 1px solid #999999; border-radius: 8px; background-color: palette(base); }"));
    auto* pageLayout=Layout::vertical(chatPage);

    auto* header=new QFrame(chatPage);
    header->setObjectName("mockHeader");
    header->setStyleSheet(QStringLiteral("QFrame#mockHeader { border-bottom: 1px solid #999999; }"));
    auto* headerLayout=Layout::horizontal(header);
    headerLayout->setContentsMargins(12,8,12,8);
    headerLayout->setSpacing(10);
    auto* avatar=new QLabel(QStringLiteral("A"),header);
    avatar->setFixedSize(36,36);
    avatar->setAlignment(Qt::AlignCenter);
    avatar->setStyleSheet(QStringLiteral("background-color: #6C8EBF; color: white; border-radius: 18px; font-weight: bold;"));
    headerLayout->addWidget(avatar);
    auto* title=new QLabel(QStringLiteral("Alice"),header);
    title->setStyleSheet(QStringLiteral("font-weight: bold; font-size: 15px;"));
    headerLayout->addWidget(title);
    headerLayout->addStretch(1);
    auto* headerButton=new QPushButton(QStringLiteral("Header button"),header);
    headerLayout->addWidget(headerButton);
    pageLayout->addWidget(header);

    auto* messagesArea=new QFrame(chatPage);
    messagesArea->setObjectName("messagesArea");
    auto* messagesLayout=Layout::vertical(messagesArea);
    messagesLayout->setContentsMargins(12,12,12,12);
    messagesLayout->setSpacing(8);
    pageLayout->addWidget(messagesArea,1);

    auto* composer=new QFrame(chatPage);
    auto* composerLayout=Layout::horizontal(composer);
    composerLayout->setContentsMargins(12,8,12,8);
    composerLayout->setSpacing(8);
    auto* composerEdit=new QLineEdit(composer);
    composerEdit->setPlaceholderText(QStringLiteral("Type a message (the composer is not covered)"));
    composerLayout->addWidget(composerEdit,1);
    auto* sendButton=new QPushButton(QStringLiteral("Send"),composer);
    composerLayout->addWidget(sendButton);
    pageLayout->addWidget(composer);

    rootLayout->addWidget(chatPage,1);

    // the whole integration of a consumer: install on the area to cover
    auto* zipper=ZipperReveal::install(messagesArea);

    // --- controls ---

    auto* controlsFrame=new QFrame();
    auto* controlsLayout=Layout::horizontal(controlsFrame);
    controlsLayout->setSpacing(8);
    rootLayout->addWidget(controlsFrame);

    controlsLayout->addWidget(new QLabel(QStringLiteral("Look:")));
    auto* lookCombo=new QComboBox();
    lookCombo->addItem(QStringLiteral("Data"),static_cast<int>(ZipperReveal::Look::Data));
    lookCombo->addItem(QStringLiteral("Classic"),static_cast<int>(ZipperReveal::Look::Classic));
    controlsLayout->addWidget(lookCombo);

    controlsLayout->addWidget(new QLabel(QStringLiteral("Texture:")));
    auto* textureCombo=new QComboBox();
    textureCombo->addItem(QStringLiteral("Grid"),static_cast<int>(ZipperReveal::Texture::Grid));
    textureCombo->addItem(QStringLiteral("Canvas"),static_cast<int>(ZipperReveal::Texture::Canvas));
    textureCombo->addItem(QStringLiteral("Denim"),static_cast<int>(ZipperReveal::Texture::Denim));
    textureCombo->addItem(QStringLiteral("Leather"),static_cast<int>(ZipperReveal::Texture::Leather));
    textureCombo->addItem(QStringLiteral("Felt"),static_cast<int>(ZipperReveal::Texture::Felt));
    textureCombo->addItem(QStringLiteral("Plain"),static_cast<int>(ZipperReveal::Texture::Plain));
    controlsLayout->addWidget(textureCombo);

    controlsLayout->addWidget(new QLabel(QStringLiteral("Protection:")));
    auto* protectionCombo=new QComboBox();
    protectionCombo->addItem(QStringLiteral("End-to-end"),static_cast<int>(Protection::EndToEnd));
    protectionCombo->addItem(QStringLiteral("End-to-end + on device"),static_cast<int>(Protection::EndToEndOnDevice));
    protectionCombo->addItem(QStringLiteral("Unencrypted (plain zipper)"),static_cast<int>(Protection::None));
    controlsLayout->addWidget(protectionCombo);

    controlsLayout->addStretch(1);

    auto* timingFrame=new QFrame();
    auto* timingLayout=Layout::horizontal(timingFrame);
    timingLayout->setSpacing(8);
    rootLayout->addWidget(timingFrame);

    timingLayout->addWidget(new QLabel(QStringLiteral("Load, ms:")));
    auto* loadSpin=new QSpinBox();
    loadSpin->setRange(0,10000);
    loadSpin->setSingleStep(100);
    loadSpin->setValue(1200);
    timingLayout->addWidget(loadSpin);

    timingLayout->addWidget(new QLabel(QStringLiteral("Opening, ms:")));
    auto* durationSpin=new QSpinBox();
    durationSpin->setRange(0,5000);
    durationSpin->setSingleStep(100);
    durationSpin->setValue(zipper->openDurationMs());
    timingLayout->addWidget(durationSpin);

    timingLayout->addWidget(new QLabel(QStringLiteral("Min closed, ms:")));
    auto* holdSpin=new QSpinBox();
    holdSpin->setRange(0,5000);
    holdSpin->setSingleStep(50);
    holdSpin->setValue(zipper->minClosedMs());
    timingLayout->addWidget(holdSpin);

    timingLayout->addStretch(1);

    auto* actionsFrame=new QFrame();
    auto* actionsLayout=Layout::horizontal(actionsFrame);
    actionsLayout->setSpacing(8);
    rootLayout->addWidget(actionsFrame);

    auto* openButton=new QPushButton(QStringLiteral("Open chat"));
    actionsLayout->addWidget(openButton);
    auto* cancelButton=new QPushButton(QStringLiteral("Dismiss"));
    actionsLayout->addWidget(cancelButton);
    auto* themeButton=new QPushButton(QStringLiteral("Toggle light/dark"));
    actionsLayout->addWidget(themeButton);
    auto* statusLabel=new QLabel(QStringLiteral("Idle"));
    actionsLayout->addWidget(statusLabel,1);

    // --- behaviour ---

    // Texture and the timing values are plain properties: a repolish (theme toggle) re-applies the
    // timing values from QSS, so everything is pushed again from the controls whenever needed.
    auto applyParams=[=]()
    {
        zipper->setLookValue(static_cast<ZipperReveal::Look>(lookCombo->currentData().toInt()));
        zipper->setTextureValue(static_cast<ZipperReveal::Texture>(textureCombo->currentData().toInt()));
        zipper->setOpenDurationMs(durationSpin->value());
        zipper->setMinClosedMs(holdSpin->value());
    };

    auto fillMessages=[=]()
    {
        const char* texts[]={
            "Hi! Did the new build come through?",
            "Yes, it is on the server since the morning.",
            "Great. Which one should I test first?",
            "Start with the chat page: the first open should feel quick.",
            "On it.",
            "By the way, the header already shows who you are talking to.",
            "Right, and the lock is next to the name.",
            "Exactly. See you in the afternoon!"
        };
        bool mine=false;
        for (const char* text : texts)
        {
            auto* bubble=makeBubble(QString::fromUtf8(text),mine,messagesArea);
            messagesLayout->addWidget(bubble,0,mine ? Qt::AlignRight : Qt::AlignLeft);
            mine=!mine;
        }
        messagesLayout->addStretch(1);
    };

    auto clearMessages=[=]()
    {
        while (auto* item=messagesLayout->takeAt(0))
        {
            if (auto* widget=item->widget())
            {
                widget->deleteLater();
            }
            delete item;
        }
    };

    QObject::connect(zipper,&ZipperReveal::opening,statusLabel,[statusLabel](){statusLabel->setText(QStringLiteral("Opening..."));});
    QObject::connect(zipper,&ZipperReveal::finished,statusLabel,[statusLabel](){statusLabel->setText(QStringLiteral("Finished"));});

    QObject::connect(openButton,&QPushButton::clicked,zipper,
        [=]()
        {
            applyParams();
            clearMessages();
            zipper->setBadge(makeBadge(static_cast<Protection>(protectionCombo->currentData().toInt())));
            zipper->showClosed();
            statusLabel->setText(QStringLiteral("Loading..."));

            // The fake load. "Ready" here means what it means in the real page: the rows are built
            // and laid out, so open() is called one event-loop pass after they were added.
            QTimer::singleShot(loadSpin->value(),zipper,
                [=]()
                {
                    fillMessages();
                    QTimer::singleShot(0,zipper,[zipper](){zipper->open();});
                }
            );
        }
    );

    QObject::connect(cancelButton,&QPushButton::clicked,zipper,
        [=]()
        {
            zipper->dismiss();
            statusLabel->setText(QStringLiteral("Dismissed"));
        }
    );

    QObject::connect(themeButton,&QPushButton::clicked,&w,
        [=]()
        {
            auto mode=Style::instance().styleSheetMode();
            auto newMode=(mode==Style::StyleSheetMode::Dark)
                            ? Style::StyleSheetMode::Light
                            : Style::StyleSheetMode::Dark;
            Style::instance().setStyleSheetMode(newMode);
            Style::instance().applyStyleSheet(true);
            applyParams();
        }
    );

    QObject::connect(textureCombo,&QComboBox::currentIndexChanged,zipper,[=](int){applyParams();});
    QObject::connect(lookCombo,&QComboBox::currentIndexChanged,zipper,[=](int){applyParams();});

    applyParams();
    fillMessages();

    w.setCentralWidget(central);
    w.resize(820,900);
    w.show();

    return app.exec();
}
