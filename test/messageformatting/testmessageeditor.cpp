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

/** @file uise/test/messageformatting/testmessageeditor.cpp
*
*  Tests MessageEditor/AbstractMessageEditor/MessageEditorToolbar's Stage 5a additions
*  (task-message-formatting-plan.md): the three-value MessageEditingMode, the deprecated
*  Qt::TextFormat forwarding, the formatting toolbar, and the expand/max-height toggle.
*
*  Almost every case here constructs a QWidget or touches a QTextDocument through a live
*  MessageEditor, so almost every case is marshalled onto the GUI thread via
*  TestThread::execGuiThread() -- the opposite balance from testsyntaxhighlighter.cpp's pure
*  tokenizer cases, and the same reasoning as every case in testmarkdownrenderer.cpp. Widgets are
*  stack-allocated inside the lambda and never shown -- isHidden() is used throughout instead of
*  isVisible(), since an unshown widget's isVisible() is always false regardless of what was
*  explicitly requested.
*
*/

/****************************************************************************/

#include <boost/test/unit_test.hpp>

#include <utility>
#include <vector>

#include <QSignalSpy>
#include <QApplication>
#include <QPushButton>
#include <QFrame>
#include <QBoxLayout>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QElapsedTimer>
#include <QTextDocument>
#include <QTextCursor>
#include <QTextTable>
#include <QTextList>
#include <QTextFormat>
#include <QMetaObject>
#include <QPoint>
#include <QFont>
#include <QColor>
#include <QTextLayout>
#include <QFontMetricsF>
#include <QTextFrame>
#include <QMimeData>
#include <QClipboard>
#include <QImage>
#include <QPixmap>
#include <QUrl>
#include <QVariant>

#include <uise/test/uise-testthread.hpp>

#include <uise/desktop/style.hpp>
#include <uise/desktop/utils/layout.hpp>
#include <uise/desktop/chatmessagetext.hpp>
#include <uise/desktop/messageeditor.hpp>
#include <uise/desktop/messageeditortoolbar.hpp>
#include <uise/desktop/icontextbutton.hpp>
#include <uise/desktop/pushbutton.hpp>
#include <uise/desktop/dropdownmenu.hpp>
#include <uise/desktop/hyperlinkdialog.hpp>
#include <uise/desktop/markdownrenderer.hpp>
#include <uise/desktop/reactioniconpack.hpp>
#include <uise/desktop/emojigallerydialog.hpp>

using namespace UISE_DESKTOP_NAMESPACE;
using namespace UISE_TEST_NAMESPACE;

namespace {

//! Minimal AbstractMessageEditor stub with every pure virtual trivially implemented -- used only
//! to test the deprecated updateEditingMode()/updateMessageEditingMode() hook chain in
//! isolation, without pulling in MessageEditor's own (now-removed) override of the deprecated
//! hook.
class StubMessageEditor : public AbstractMessageEditor
{
    public:

        using AbstractMessageEditor::AbstractMessageEditor;

        bool legacyHookCalled=false;

        void loadText(const QString&, TextFormat) override {}
        QString text(TextFormat) const override { return {}; }
        QString selectedText(TextFormat) const override { return {}; }
        void setFocusIn() override {}
        void setPlaceHolderText(const QString&) override {}
        bool hasSelection() const override { return false; }
        bool isEmpty() const override { return true; }
        bool canPasteFromClipboard() const override { return false; }
        void setMaxLength(int length) override { m_maxLength=length; }
        int maxLength() const override { return m_maxLength; }
        void addLeadingWidget(QWidget*) override {}
        void addTrailingWidget(QWidget*) override {}
        void selectAll() override {}
        void clearSelection() override {}
        void clear() override {}
        void cut() override {}
        void copy() override {}
        void paste() override {}

    protected:

        void updateEditingMode() override
        {
            legacyHookCalled=true;
        }

    private:

        int m_maxLength=0;
};

//! MessageEditor subclass overriding the deprecated hook directly -- used to prove MessageEditor
//! itself no longer chains into it (documented accepted break, Stage 5a).
class SubMessageEditor : public MessageEditor
{
    public:

        using MessageEditor::MessageEditor;

        bool legacyHookCalled=false;

    protected:

        void updateEditingMode() override
        {
            legacyHookCalled=true;
        }
};

}

BOOST_AUTO_TEST_SUITE(TestMessageEditor)

BOOST_AUTO_TEST_CASE(TestModeConversionRoundTrip)
{
    UISE_TEST_CHECK(messageEditingModeFromTextFormat(Qt::PlainText)==MessageEditingMode::Plaintext);
    UISE_TEST_CHECK(messageEditingModeFromTextFormat(Qt::RichText)==MessageEditingMode::Wysiwyg);
    UISE_TEST_CHECK(messageEditingModeFromTextFormat(Qt::AutoText)==MessageEditingMode::Markdown);
    UISE_TEST_CHECK(messageEditingModeFromTextFormat(Qt::MarkdownText)==MessageEditingMode::Markdown);

    UISE_TEST_CHECK(textFormatFromMessageEditingMode(MessageEditingMode::Plaintext)==Qt::PlainText);
    UISE_TEST_CHECK(textFormatFromMessageEditingMode(MessageEditingMode::Wysiwyg)==Qt::RichText);
    UISE_TEST_CHECK(textFormatFromMessageEditingMode(MessageEditingMode::Markdown)==Qt::AutoText);

    // Documented lossy leg: Qt::MarkdownText round-trips to Qt::AutoText, not back to itself.
    auto roundTripped=textFormatFromMessageEditingMode(messageEditingModeFromTextFormat(Qt::MarkdownText));
    UISE_TEST_CHECK(roundTripped==Qt::AutoText);
}

BOOST_AUTO_TEST_CASE(TestDefaultModeMatchesLegacyRichText)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            UISE_TEST_CHECK(editor.messageEditingMode()==MessageEditingMode::Wysiwyg);
            UISE_TEST_CHECK(editor.editingMode()==Qt::RichText);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestLegacyPlainTextModeUnchanged)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setEditingMode(Qt::PlainText);
            UISE_TEST_CHECK(editor.messageEditingMode()==MessageEditingMode::Plaintext);
            UISE_TEST_CHECK(editor.editingMode()==Qt::PlainText);

            editor.loadText(QStringLiteral("**a**"),TextFormat::Plain);
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Plain),QStringLiteral("**a**"));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestDeprecatedUpdateEditingModeHookStillCalled)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            StubMessageEditor editor;
            UISE_TEST_CHECK(!editor.legacyHookCalled);
            editor.setMessageEditingMode(MessageEditingMode::Plaintext);
            UISE_TEST_CHECK(editor.legacyHookCalled);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestMessageEditorDoesNotRunLegacyHook)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            SubMessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Plaintext);
            UISE_TEST_CHECK(!editor.legacyHookCalled);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestMarkdownModeDoesNotEscapeSource)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Markdown);

            auto source=QStringLiteral("**bold** and `x`");
            editor.loadText(source,TextFormat::Markdown);

            // The headline Stage 5a fix: the document IS the markdown source in this mode, so
            // reading it back as Markdown must return it VERBATIM -- toMarkdown() on a plain
            // document would backslash-escape it instead.
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Markdown),source);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestPlaintextModeStillEscapesMarkdown)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Plaintext);

            editor.loadText(QStringLiteral("**bold**"),TextFormat::Markdown);
            auto md=editor.text(TextFormat::Markdown);

            // Deliberate asymmetry: literal text typed in Plaintext mode must still escape when
            // read as markdown, so it round-trips as the same literal characters elsewhere.
            UISE_TEST_CHECK(md.contains(QStringLiteral("\\")));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestWysiwygMarkdownRoundTrip)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.loadText(QStringLiteral("**bold**"),TextFormat::Markdown);
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Plain),QStringLiteral("bold"));
            UISE_TEST_CHECK(editor.text(TextFormat::Markdown).contains(QStringLiteral("**bold**")));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestModeSwitchWysiwygToMarkdownShowsSource)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.loadText(QStringLiteral("**bold**"),TextFormat::Markdown);
            editor.setMessageEditingMode(MessageEditingMode::Markdown);
            UISE_TEST_CHECK(editor.text(TextFormat::Plain).contains(QStringLiteral("**bold**")));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestModeSwitchMarkdownToWysiwygParsesSource)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Markdown);
            editor.loadText(QStringLiteral("**bold**"),TextFormat::Markdown);
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Plain),QStringLiteral("bold"));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestModeSwitchWysiwygToPlaintextKeepsSource)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.loadText(QStringLiteral("**bold**"),TextFormat::Markdown);
            editor.setMessageEditingMode(MessageEditingMode::Plaintext);

            // Fixed by Stage 5a: today's code lost the markup entirely (toPlainText()). The
            // markdown source is now kept as literal text instead.
            UISE_TEST_CHECK(editor.text(TextFormat::Plain).contains(QStringLiteral("**bold**")));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestModeSwitchIsIdempotent)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.loadText(QStringLiteral("**bold**"),TextFormat::Markdown);
            editor.setMessageEditingMode(MessageEditingMode::Markdown);
            auto once=editor.text(TextFormat::Plain);
            // Setting the SAME mode again must not re-round-trip the document.
            editor.setMessageEditingMode(MessageEditingMode::Markdown);
            auto twice=editor.text(TextFormat::Plain);
            UISE_TEST_CHECK_EQUAL_QSTR(once,twice);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestBoldItalicUnderlineStrikeToggle)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.loadText(QStringLiteral("word"),TextFormat::Plain);

            auto* textEdit=editor.textEdit();
            auto cursor=textEdit->textCursor();
            cursor.select(QTextCursor::Document);
            textEdit->setTextCursor(cursor);

            editor.toolbar()->button(MessageEditorToolbarButton::Bold)->click();
            UISE_TEST_CHECK(textEdit->textCursor().charFormat().fontWeight()>=QFont::DemiBold);

            editor.toolbar()->button(MessageEditorToolbarButton::Italic)->click();
            UISE_TEST_CHECK(textEdit->currentCharFormat().fontItalic());

            editor.toolbar()->button(MessageEditorToolbarButton::Underline)->click();
            UISE_TEST_CHECK(textEdit->currentCharFormat().fontUnderline());

            editor.toolbar()->button(MessageEditorToolbarButton::Strikethrough)->click();
            UISE_TEST_CHECK(textEdit->currentCharFormat().fontStrikeOut());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestInlineCodeToggle)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            // Toggling off relies on the SECOND click reading a freshly-pushed
            // MessageEditorFormatState -- syncToolbarState() only pushes one while the toolbar
            // is actually shown (cheap early-out otherwise), so expand it first.
            editor.setExpanded(true);
            editor.loadText(QStringLiteral("word"),TextFormat::Plain);
            auto* textEdit=editor.textEdit();
            auto cursor=textEdit->textCursor();
            cursor.select(QTextCursor::Document);
            textEdit->setTextCursor(cursor);

            editor.toolbar()->button(MessageEditorToolbarButton::InlineCode)->click();
            UISE_TEST_CHECK(textEdit->currentCharFormat().fontFixedPitch());

            editor.toolbar()->button(MessageEditorToolbarButton::InlineCode)->click();
            UISE_TEST_CHECK(!textEdit->currentCharFormat().fontFixedPitch());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestHeadingSetsLevelAndSizeAdjustment)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.loadText(QStringLiteral("word"),TextFormat::Plain);

            editor.toolbar()->headingMenu()->setItemChecked(2,true);
            emit editor.toolbar()->headingMenu()->itemToggled(2,true);

            auto bf=editor.textEdit()->textCursor().blockFormat();
            UISE_TEST_CHECK_EQUAL(bf.headingLevel(),2);
            UISE_TEST_CHECK_EQUAL(editor.textEdit()->textCursor().charFormat().intProperty(QTextFormat::FontSizeAdjustment),2);

            emit editor.toolbar()->headingMenu()->itemToggled(0,true);
            bf=editor.textEdit()->textCursor().blockFormat();
            UISE_TEST_CHECK(!bf.hasProperty(QTextFormat::HeadingLevel));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestBulletAndNumberedList)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            // See TestInlineCodeToggle's comment -- toggling off needs the toolbar expanded so
            // syncToolbarState() actually pushes the refreshed state back after the first click.
            editor.setExpanded(true);
            editor.loadText(QStringLiteral("item"),TextFormat::Plain);

            editor.toolbar()->button(MessageEditorToolbarButton::BulletList)->click();
            auto* list=editor.textEdit()->textCursor().currentList();
            UISE_TEST_CHECK(list!=nullptr);
            UISE_TEST_CHECK(list->format().style()==QTextListFormat::ListDisc);

            editor.toolbar()->button(MessageEditorToolbarButton::BulletList)->click();
            UISE_TEST_CHECK(editor.textEdit()->textCursor().currentList()==nullptr);
            UISE_TEST_CHECK_EQUAL(editor.textEdit()->textCursor().blockFormat().indent(),0);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestHasFormattingIsFalseForOrdinaryText)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            UISE_TEST_CHECK(!editor.hasFormatting());   // empty

            editor.loadText(QStringLiteral("Привет! Как дела?"),TextFormat::Plain);
            UISE_TEST_CHECK(!editor.hasFormatting());

            // Markdown-special characters that are NOT markdown: a lone asterisk is not emphasis,
            // and nothing was applied. This is the case the document walk exists for -- comparing
            // the MARKDOWN serialization instead would see the escaped "2 \* 3" and call it
            // formatted.
            editor.loadText(QStringLiteral("2 * 3 = 6, 50% off, a_b_c"),TextFormat::Plain);
            UISE_TEST_CHECK(!editor.hasFormatting());

            editor.loadText(QStringLiteral("line one\nline two"),TextFormat::Plain);
            UISE_TEST_CHECK(!editor.hasFormatting());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestHasFormattingIsTrueForAppliedFormatting)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setExpanded(true);
            editor.loadText(QStringLiteral("word"),TextFormat::Plain);
            UISE_TEST_REQUIRE(!editor.hasFormatting());

            editor.textEdit()->selectAll();
            editor.toolbar()->button(MessageEditorToolbarButton::Bold)->click();
            UISE_TEST_CHECK(editor.hasFormatting());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestHasFormattingIsTrueForAppliedBlockFormatting)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setExpanded(true);
            editor.loadText(QStringLiteral("item"),TextFormat::Plain);
            UISE_TEST_REQUIRE(!editor.hasFormatting());

            editor.toolbar()->button(MessageEditorToolbarButton::BulletList)->click();
            UISE_TEST_CHECK(editor.hasFormatting());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestHasFormattingCatchesHandTypedMarkdownSyntax)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            // Nothing is APPLIED in any of these -- the text simply IS markdown, which only the
            // render-based second step can see. A fenced code block is the one that matters most:
            // this editor's fences are ordinary text carrying no block properties at all
            // (convertCodeBlocksToText()), so the document walk finds nothing on them.
            MessageEditor editor;

            editor.loadText(QStringLiteral("```\nint x = 1;\n```"),TextFormat::Plain);
            UISE_TEST_CHECK(editor.hasFormatting());

            editor.loadText(QStringLiteral("**bold**"),TextFormat::Plain);
            UISE_TEST_CHECK(editor.hasFormatting());

            editor.loadText(QStringLiteral("- one\n- two"),TextFormat::Plain);
            UISE_TEST_CHECK(editor.hasFormatting());

            editor.loadText(QStringLiteral("# Heading"),TextFormat::Plain);
            UISE_TEST_CHECK(editor.hasFormatting());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestHasAppliedFormattingCatchesClosedCodeFence)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            // A closed literal code fence IS applied formatting (the user chose a code block, via
            // the toolbar or by typing the delimiters), even though it carries no block/char
            // property in this editor's document (convertCodeBlocksToText()) -- unlike
            // TestHasFormattingCatchesHandTypedMarkdownSyntax above, this must be caught by
            // hasAppliedFormatting() itself, not only by hasFormatting()'s rendering fallback: this
            // is exactly the case whitemdesktop's ChatPageBottom::textMessageFormat() needs, since
            // it only asks hasAppliedFormatting() in WYSIWYG mode.
            MessageEditor editor;

            editor.loadText(QStringLiteral("```cpp\nint x = 1;\n```"),TextFormat::Plain);
            UISE_TEST_CHECK(editor.hasAppliedFormatting());

            // Indentation inside the fence must not matter -- the fence is what makes it a code
            // block, not the absence of leading whitespace.
            editor.loadText(QStringLiteral("```\n    indented line\n```"),TextFormat::Plain);
            UISE_TEST_CHECK(editor.hasAppliedFormatting());

            // An UNCLOSED fence is left as ordinary text -- nothing to promote the rest of the
            // message to a code block against.
            editor.loadText(QStringLiteral("```\nno closing fence"),TextFormat::Plain);
            UISE_TEST_CHECK(!editor.hasAppliedFormatting());

            // Still false for hand-typed inline markdown syntax with no fence and nothing applied
            // -- that is hasFormatting()'s step 2 to catch, not this one.
            editor.loadText(QStringLiteral("**bold**"),TextFormat::Plain);
            UISE_TEST_CHECK(!editor.hasAppliedFormatting());

            // The toolbar's own "insert code block" action must be caught too.
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.loadText(QString(),TextFormat::Plain);
            UISE_TEST_REQUIRE(!editor.hasAppliedFormatting());
            editor.toolbar()->button(MessageEditorToolbarButton::CodeBlock)->click();
            UISE_TEST_CHECK(editor.hasAppliedFormatting());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestHeadingOnEmptyEditorFormatsWhatIsTypedNext)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            // No loadText() -- the whole point is the EMPTY document at position 0. A heading set
            // here used to change nothing visible: mergeCharFormat() applies to a selection, and
            // an empty block has no characters to select, so the size/weight only appeared after a
            // round trip through markdown.
            emit editor.toolbar()->headingMenu()->itemToggled(2,true);

            UISE_TEST_CHECK_EQUAL(editor.textEdit()->textCursor().blockFormat().headingLevel(),2);
            // The format the NEXT character will be typed in -- the only one that exists on an
            // empty block, and what makes the caret itself take the heading's height.
            const auto cf=editor.textEdit()->currentCharFormat();
            UISE_TEST_CHECK_EQUAL(cf.intProperty(QTextFormat::FontSizeAdjustment),2);
            UISE_TEST_CHECK_EQUAL(static_cast<int>(cf.fontWeight()),static_cast<int>(QFont::Bold));

            // ...and it survives all the way onto real typed text.
            auto cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("title"));
            editor.textEdit()->setTextCursor(cursor);
            UISE_TEST_CHECK_EQUAL(
                editor.textEdit()->textCursor().charFormat().intProperty(QTextFormat::FontSizeAdjustment),2);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestClearDoesNotCarryHeadingFormatIntoTheNextMessage)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            emit editor.toolbar()->headingMenu()->itemToggled(1,true);
            UISE_TEST_REQUIRE(
                editor.textEdit()->currentCharFormat().intProperty(QTextFormat::FontSizeAdjustment)==3);

            // QWidgetTextControlPrivate::setContent() deliberately re-applies the pre-clear char
            // format, so without an explicit reset the message AFTER a send would be typed in the
            // heading's size and weight.
            editor.clear();
            const auto cf=editor.textEdit()->currentCharFormat();
            UISE_TEST_CHECK_EQUAL(cf.intProperty(QTextFormat::FontSizeAdjustment),0);
            UISE_TEST_CHECK(!editor.textEdit()->textCursor().blockFormat().hasProperty(QTextFormat::HeadingLevel));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestListOnEmptyEditorHidesThePlaceholder)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setExpanded(true);
            editor.setPlaceHolderText(QStringLiteral("Write a message..."));
            // Nothing applied yet: the editor really is pristine, so the prompt belongs on screen.
            UISE_TEST_CHECK_EQUAL(editor.textEdit()->placeholderText().toStdString(),
                                  std::string{"Write a message..."});

            // Qt paints the placeholder on QTextDocument::isEmpty(), which counts CHARACTERS only
            // -- so without suppression the prompt would be drawn straight over the bullet the
            // layout is also painting.
            editor.toolbar()->button(MessageEditorToolbarButton::BulletList)->click();
            UISE_TEST_REQUIRE(editor.textEdit()->textCursor().currentList()!=nullptr);
            UISE_TEST_CHECK(editor.textEdit()->placeholderText().isEmpty());

            // Taking the list off again puts the prompt back -- the host's own value was kept, not
            // overwritten.
            editor.toolbar()->button(MessageEditorToolbarButton::BulletList)->click();
            UISE_TEST_REQUIRE(editor.textEdit()->textCursor().currentList()==nullptr);
            UISE_TEST_CHECK_EQUAL(editor.textEdit()->placeholderText().toStdString(),
                                  std::string{"Write a message..."});
        }
    );
}

BOOST_AUTO_TEST_CASE(TestHeadingOnEmptyEditorHidesThePlaceholderToo)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setPlaceHolderText(QStringLiteral("Write a message..."));

            emit editor.toolbar()->headingMenu()->itemToggled(1,true);
            UISE_TEST_CHECK(editor.textEdit()->placeholderText().isEmpty());

            // Back to plain: the editor is pristine again and so is the prompt.
            emit editor.toolbar()->headingMenu()->itemToggled(0,true);
            UISE_TEST_CHECK_EQUAL(editor.textEdit()->placeholderText().toStdString(),
                                  std::string{"Write a message..."});
        }
    );
}

BOOST_AUTO_TEST_CASE(TestPlaceholderIsUntouchedOnAnUnformattedEditor)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setPlaceHolderText(QStringLiteral("Write a message..."));

            // Typing makes the document non-empty, at which point Qt stops drawing the placeholder
            // on its own -- the suppression must not interfere either way.
            editor.loadText(QStringLiteral("hello"),TextFormat::Plain);
            UISE_TEST_CHECK_EQUAL(editor.textEdit()->placeholderText().toStdString(),
                                  std::string{"Write a message..."});

            editor.clear();
            UISE_TEST_CHECK_EQUAL(editor.textEdit()->placeholderText().toStdString(),
                                  std::string{"Write a message..."});
        }
    );
}

BOOST_AUTO_TEST_CASE(TestListLevelCanBeSteppedUpAndDown)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setExpanded(true);
            editor.loadText(QStringLiteral("item"),TextFormat::Plain);

            editor.toolbar()->button(MessageEditorToolbarButton::BulletList)->click();
            auto* first=editor.textEdit()->textCursor().currentList();
            UISE_TEST_REQUIRE(first!=nullptr);
            UISE_TEST_CHECK_EQUAL(first->format().indent(),1);

            emit editor.toolbar()->indentIncreaseRequested();
            auto* deeper=editor.textEdit()->textCursor().currentList();
            UISE_TEST_REQUIRE(deeper!=nullptr);
            UISE_TEST_CHECK_EQUAL(deeper->format().indent(),2);
            // A NEW list object, not the same one re-levelled: editing the shared format in
            // place would drag every sibling item down a level too.
            UISE_TEST_CHECK(deeper!=first);

            emit editor.toolbar()->indentDecreaseRequested();
            UISE_TEST_REQUIRE(editor.textEdit()->textCursor().currentList()!=nullptr);
            UISE_TEST_CHECK_EQUAL(editor.textEdit()->textCursor().currentList()->format().indent(),1);

            // Stepping out of the last level leaves the list entirely rather than leaving an
            // indent-0 list Qt draws without a marker.
            emit editor.toolbar()->indentDecreaseRequested();
            UISE_TEST_CHECK(editor.textEdit()->textCursor().currentList()==nullptr);
            UISE_TEST_CHECK_EQUAL(editor.textEdit()->textCursor().blockFormat().indent(),0);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestListIndentWidthMatchesViewer)
{
    // A message composed in the editor and the same message rendered in a bubble must indent
    // their lists identically -- side by side in the demo, a mismatch is the first thing the eye
    // catches. The two constants are duplicated so neither header includes the other; this is
    // what stops them drifting.
    UISE_TEST_CHECK_EQUAL(static_cast<int>(EnhancedTextEdit::DefaultListIndentWidth),
                          static_cast<int>(ChatMessageTextBrowser::DefaultListIndentWidth));
}

BOOST_AUTO_TEST_CASE(TestListIndentWidthIsAdjustable)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            // Half Qt's own 40px default, which is what makes a one-level list sit so far from
            // the margin. A document property, not anything CSS can reach.
            UISE_TEST_CHECK_EQUAL(static_cast<int>(editor.listIndentWidth()),
                                  static_cast<int>(EnhancedTextEdit::DefaultListIndentWidth));
            UISE_TEST_CHECK(EnhancedTextEdit::DefaultListIndentWidth<40.0);

            // Survives a content reload -- setMarkdown/setHtml/setPlainText all leave
            // QTextDocument::indentWidth() alone, so it never needs re-applying.
            editor.loadText(QStringLiteral("- a\n- b"),TextFormat::Markdown);
            UISE_TEST_CHECK_EQUAL(static_cast<int>(editor.listIndentWidth()),
                                  static_cast<int>(EnhancedTextEdit::DefaultListIndentWidth));
            editor.setListIndentWidth(18);
            UISE_TEST_CHECK_EQUAL(static_cast<int>(editor.listIndentWidth()),18);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestBlockquoteUsesClearPropertyOnRemoval)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            // See TestInlineCodeToggle's comment -- toggling off needs the toolbar expanded so
            // syncToolbarState() actually pushes the refreshed state back after the first click.
            editor.setExpanded(true);
            editor.loadText(QStringLiteral("quoted"),TextFormat::Plain);

            editor.toolbar()->button(MessageEditorToolbarButton::Blockquote)->click();
            UISE_TEST_CHECK(editor.textEdit()->textCursor().blockFormat().hasProperty(QTextFormat::BlockQuoteLevel));

            editor.toolbar()->button(MessageEditorToolbarButton::Blockquote)->click();
            // Must be a real property REMOVAL, not set-to-0 -- the markdown writer tests
            // hasProperty(), not the value.
            UISE_TEST_CHECK(!editor.textEdit()->textCursor().blockFormat().hasProperty(QTextFormat::BlockQuoteLevel));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestBlockquoteRoundTripsThroughToMarkdown)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.loadText(QStringLiteral("quoted line"),TextFormat::Plain);
            editor.toolbar()->button(MessageEditorToolbarButton::Blockquote)->click();
            UISE_TEST_CHECK(editor.text(TextFormat::Markdown).contains(QStringLiteral(">")));
        }
    );
}

namespace {

//! U+00A0, the character a paragraph indent is made of -- see MessageEditor::applyIndentStep().
const QChar NoBreakSpace(0x00a0);

//! The literal U+1F44D character, i.e. DefaultReactionIconPack's "thumbsup" emojiCode.
QString thumbsUpChar()
{
    return QString::fromUcs4(U"\U0001F44D");
}

//! U+2764 HEAVY BLACK HEART plus U+FE0F VARIATION SELECTOR-16 -- DefaultReactionIconPack's
//! "heart" emojiTEXT (not the bare emojiCode: U+2764 is one of the BMP symbols Unicode gives a
//! default TEXT presentation, so ReactionIconInfo::emojiText carries the selector that makes it
//! render in colour, and that selector form is what insertEmoji()'s export writes into text). A
//! SECOND default-pack emoji, distinct from thumbsUpChar(), for tests that need two different
//! ones.
QString heartChar()
{
    return QString::fromUcs4(U"\U00002764\U0000FE0F");
}

//! Whether the editor's document holds at least one emoji IMAGE fragment.
bool hasEmojiImage(MessageEditor& editor)
{
    auto* doc=editor.textEdit()->document();
    for (auto block=doc->begin(); block.isValid(); block=block.next())
    {
        for (auto it=block.begin(); !it.atEnd(); ++it)
        {
            const auto format=it.fragment().charFormat();
            if (format.isImageFormat()
                && isEmojiSrc(format.toImageFormat().name()))
            {
                return true;
            }
        }
    }
    return false;
}

//! Total number of emoji embedded objects across the editor's document -- NOT the number of
//! fragments, since Qt's QTextDocumentPrivate::unite() merges adjacent identical-format
//! insertions (the same emoji picked several times in a row) into one fragment carrying several
//! U+FFFC characters. See embeddedObjectCount()'s own doc comment in markdownrenderer.hpp.
int emojiImageCount(MessageEditor& editor)
{
    int count=0;
    auto* doc=editor.textEdit()->document();
    for (auto block=doc->begin(); block.isValid(); block=block.next())
    {
        for (auto it=block.begin(); !it.atEnd(); ++it)
        {
            const auto fragment=it.fragment();
            const auto format=fragment.charFormat();
            if (format.isImageFormat()
                && isEmojiSrc(format.toImageFormat().name()))
            {
                count+=embeddedObjectCount(fragment.text());
            }
        }
    }
    return count;
}

//! Put the caret in a MessageEditor's document without selecting anything.
void placeCaret(MessageEditor& editor, int blockIndex, int offset=0)
{
    auto* textEdit=editor.textEdit();
    const auto block=textEdit->document()->findBlockByNumber(blockIndex);
    QTextCursor cursor(block);
    cursor.setPosition(block.position()+offset);
    textEdit->setTextCursor(cursor);
}

//! itemText() of one list item, e.g. "2." -- what the EDITOR actually draws in front of it, as
//! opposed to what the exported markdown claims.
QString itemMarker(MessageEditor& editor, int blockIndex)
{
    const auto block=editor.textEdit()->document()->findBlockByNumber(blockIndex);
    auto* list=block.textList();
    return list==nullptr ? QString{} : list->itemText(block);
}

QTextList* listOf(MessageEditor& editor, int blockIndex)
{
    return editor.textEdit()->document()->findBlockByNumber(blockIndex).textList();
}

//! Select from the start of block `from` to the end of block `to`, inclusive.
void selectBlocks(MessageEditor& editor, int from, int to)
{
    auto* textEdit=editor.textEdit();
    auto* document=textEdit->document();
    QTextCursor cursor(document->findBlockByNumber(from));
    const auto last=document->findBlockByNumber(to);
    cursor.setPosition(last.position()+last.length()-1,QTextCursor::KeepAnchor);
    textEdit->setTextCursor(cursor);
}

void pressTab(MessageEditor& editor, bool shift=false)
{
    QKeyEvent event(QEvent::KeyPress,
                    shift ? Qt::Key_Backtab : Qt::Key_Tab,
                    shift ? Qt::ShiftModifier : Qt::NoModifier);
    QApplication::sendEvent(editor.textEdit(),&event);
}

}

namespace {

//! Text of a code fence delimiter line, or empty. Mirrors the editor's own fenceRun().
bool isFenceLine(const QString& line)
{
    const auto trimmed=line.trimmed();
    return trimmed.startsWith(QStringLiteral("```")) || trimmed.startsWith(QStringLiteral("~~~"));
}

bool styledAsCode(MessageEditor& editor, int blockIndex)
{
    const auto formats=editor.textEdit()->document()
                           ->findBlockByNumber(blockIndex).layout()->formats();
    return !formats.isEmpty() && formats.first().format.fontFixedPitch();
}

}

BOOST_AUTO_TEST_CASE(TestCodeBlockButtonInsertsThreeVisibleLines)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.toolbar()->button(MessageEditorToolbarButton::CodeBlock)->click();

            // Three ordinary lines of TEXT and no block properties at all. The fences being in
            // the document is the whole point: they are visible, and a language tag can be typed
            // onto the opening one without leaving WYSIWYG.
            auto* document=editor.textEdit()->document();
            UISE_TEST_REQUIRE(document->blockCount()==3);
            UISE_TEST_CHECK(isFenceLine(document->findBlockByNumber(0).text()));
            UISE_TEST_CHECK(!document->findBlockByNumber(1).text().isEmpty());
            UISE_TEST_CHECK(isFenceLine(document->findBlockByNumber(2).text()));

            UISE_TEST_CHECK(!document->findBlockByNumber(0).blockFormat()
                                 .hasProperty(QTextFormat::BlockCodeFence));
            UISE_TEST_CHECK(!document->findBlockByNumber(1).blockFormat().nonBreakableLines());

            // Placeholder selected, so the first keystroke replaces it.
            UISE_TEST_CHECK(editor.textEdit()->textCursor().hasSelection());

            UISE_TEST_CHECK(editor.text(TextFormat::Markdown).contains(QStringLiteral("```")));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestCodeFenceWithLanguageSurvivesExport)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.loadText(
                QStringLiteral("```cpp\nauto x = *p;\nif (a[i] < b) { }\n```"),TextFormat::Plain);

            // The headline case. Left to itself qtextmarkdownwriter turns these three paragraphs
            // into "\\```cpp", "auto x = \\*p;" and "if (a\\[i] < b) { }" -- and an ESCAPED fence
            // is not a fence, so the block silently stops being code at all. restoreCodeFences()
            // undoes exactly that, and only between fences.
            const auto markdown=editor.text(TextFormat::Markdown);
            UISE_TEST_CHECK(markdown.contains(QStringLiteral("```cpp")));
            UISE_TEST_CHECK(markdown.contains(QStringLiteral("auto x = *p;")));
            UISE_TEST_CHECK(markdown.contains(QStringLiteral("if (a[i] < b) { }")));
            UISE_TEST_CHECK(!markdown.contains(QLatin1Char('\\')));

            // Qt also writes a blank line between every pair of paragraphs, which inside a fence
            // would be content -- the code would arrive double-spaced.
            UISE_TEST_CHECK(!markdown.contains(QStringLiteral("```cpp\n\n")));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestCodeFenceKeepsRealBackslashes)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.loadText(QStringLiteral("```\nprintf(\"\\n\");\n```"),TextFormat::Plain);

            // The un-escape is an exact inverse rather than a heuristic: the writer DOUBLES every
            // backslash already present, so one round of un-escaping restores it rather than
            // eating it.
            UISE_TEST_CHECK(editor.text(TextFormat::Markdown)
                                .contains(QStringLiteral("printf(\"\\n\");")));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestProseOutsideFenceStaysEscaped)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.loadText(QStringLiteral("a [x] outside\n```\nc * d inside\n```"),
                            TextFormat::Plain);

            // Only text BETWEEN fences is touched. Ordinary prose keeps Qt's escaping, which is
            // what stops it being read as markup by the far end.
            const auto markdown=editor.text(TextFormat::Markdown);
            UISE_TEST_CHECK(markdown.contains(QStringLiteral("c * d inside")));
            UISE_TEST_CHECK(markdown.contains(QStringLiteral("\\[")));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestMarkdownImportRestoresVisibleFences)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.textEdit()->setCodeBlockColor(QColor(0x44,0x44,0x44));

            // Qt's markdown importer CONSUMES the fences into block properties, so a code block
            // loaded into WYSIWYG used to have no "```" anywhere in the document and its language
            // tag vanished from view entirely. convertCodeBlocksToText() puts both back as text.
            editor.loadText(QStringLiteral("before\n\n```cpp\nauto x = *p;\n```\n\nafter\n"),
                            TextFormat::Markdown);

            const auto plain=editor.text(TextFormat::Plain);
            UISE_TEST_CHECK(plain.contains(QStringLiteral("```cpp")));
            UISE_TEST_CHECK(plain.contains(QStringLiteral("auto x = *p;")));

            auto* document=editor.textEdit()->document();
            UISE_TEST_REQUIRE(document->blockCount()==5);
            UISE_TEST_CHECK(!styledAsCode(editor,0));
            UISE_TEST_CHECK(styledAsCode(editor,1));
            UISE_TEST_CHECK(styledAsCode(editor,2));
            UISE_TEST_CHECK(styledAsCode(editor,3));
            UISE_TEST_CHECK(!styledAsCode(editor,4));

            // No property-based code block is left anywhere -- restoreCodeFences() is only safe
            // because of that: Qt writes its OWN fences with the content unescaped, so unescaping
            // those as well would eat real backslashes.
            for (auto block=document->begin(); block!=document->end(); block=block.next())
            {
                UISE_TEST_CHECK(!block.blockFormat().hasProperty(QTextFormat::BlockCodeFence));
                UISE_TEST_CHECK(!block.blockFormat().nonBreakableLines());
            }

            // ...and it exports back to what came in.
            const auto markdown=editor.text(TextFormat::Markdown);
            UISE_TEST_CHECK(markdown.contains(QStringLiteral("```cpp")));
            UISE_TEST_CHECK(markdown.contains(QStringLiteral("auto x = *p;")));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestCodeFenceHighlightIsDisplayOnly)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.textEdit()->setCodeBlockColor(QColor(0x44,0x44,0x44));
            editor.loadText(QStringLiteral("```\nint x = 1;\n```"),TextFormat::Plain);

            UISE_TEST_CHECK(styledAsCode(editor,1));

            // Same terms as the blockquote colour: nothing is written into the document, so
            // nothing is baked in, nothing leaks into an export, and a theme switch is free.
            const auto fragment=editor.textEdit()->document()
                                    ->findBlockByNumber(1).begin().fragment();
            UISE_TEST_CHECK(!fragment.charFormat().fontFixedPitch());
            UISE_TEST_CHECK(!fragment.charFormat().hasProperty(QTextFormat::ForegroundBrush));
            UISE_TEST_CHECK(!editor.text(TextFormat::Html).contains(QStringLiteral("#444444")));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestCodeBlockRoundTripsThroughToMarkdown)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.loadText(QStringLiteral("int x = 1;"),TextFormat::Plain);
            editor.toolbar()->button(MessageEditorToolbarButton::CodeBlock)->click();
            UISE_TEST_CHECK(editor.text(TextFormat::Markdown).contains(QStringLiteral("`")));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestTableInsertion)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            emit editor.toolbar()->tableRequested(2,3);

            // Read through the WIDGET's own cursor, not a fresh one: insertTable() repositions
            // only the cursor copy it was handed, so this also pins down that applyTable()
            // assigns that copy back and the visible caret really does land in the first cell.
            auto* table=editor.textEdit()->textCursor().currentTable();
            UISE_TEST_CHECK(table!=nullptr);
            if (table!=nullptr)
            {
                UISE_TEST_CHECK_EQUAL(table->rows(),2);
                UISE_TEST_CHECK_EQUAL(table->columns(),3);

                // An empty table with the default format has no border and no width -- i.e. it is
                // invisible, which is exactly what a user reported. Both must be set.
                auto format=table->format();
                UISE_TEST_CHECK(format.border()>0);
                UISE_TEST_CHECK(format.borderStyle()==QTextFrameFormat::BorderStyle_Solid);
                UISE_TEST_CHECK(format.width().type()==QTextLength::PercentageLength);
                UISE_TEST_CHECK_EQUAL(static_cast<int>(format.width().rawValue()),100);

                // Regression guard, and NOT a stylistic preference: with border-collapse on, Qt
                // paints the grid only from per-CELL border properties (drawTableCell() gates
                // drawTableCellBorder() on those), while the path that draws every cell from the
                // TABLE's own border is itself gated on !borderCollapse -- so a collapsed table
                // carrying only a table-level border draws nothing whatsoever (measured: 0 border
                // pixels vs 2720 with it off).
                //
                // Note this must be set EXPLICITLY in applyTable(): QTextTableFormat's
                // constructor turns border collapse ON, so merely not asking for it leaves it
                // enabled and the table invisible. Deleting the setBorderCollapse(false) call is
                // exactly the regression this line exists to catch.
                UISE_TEST_CHECK(!format.borderCollapse());

                // The gridline must actually be paintable -- a fully transparent brush would be
                // just as invisible as no border at all.
                UISE_TEST_CHECK(format.borderBrush().style()!=Qt::NoBrush);
                UISE_TEST_CHECK_EQUAL(format.borderBrush().color().alpha(),255);

                // Theme-NEUTRAL, not palette-derived: the brush is baked into the document at
                // insert time and never re-read, so a colour picked for the current background
                // leaves every existing table invisible after a theme switch (measured: 2120
                // border pixels before, 0 after). Equal channels are what makes one colour work
                // against both the light (#FFFFFF) and dark (#000000) editor backgrounds.
                auto grid=format.borderBrush().color();
                UISE_TEST_CHECK_EQUAL(grid.red(),grid.green());
                UISE_TEST_CHECK_EQUAL(grid.green(),grid.blue());
                UISE_TEST_CHECK(grid.red()>0 && grid.red()<255);
            }
        }
    );
}

BOOST_AUTO_TEST_CASE(TestEmptyTableColumnsStillExportAsATable)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            //! Find the one table in a document, or nullptr.
            auto onlyTable=[](const QTextDocument& document) -> QTextTable*
            {
                QTextTable* found=nullptr;
                for (auto it=document.rootFrame()->begin(); !it.atEnd(); ++it)
                {
                    auto* candidate=qobject_cast<QTextTable*>(it.currentFrame());
                    if (candidate!=nullptr)
                    {
                        found=candidate;
                    }
                }
                return found;
            };

            MessageEditor editor;
            emit editor.toolbar()->tableRequested(2,3);

            auto* table=editor.textEdit()->textCursor().currentTable();
            UISE_TEST_REQUIRE(table!=nullptr);
            table->cellAt(0,0).firstCursorPosition().insertText(QStringLiteral("1"));
            table->cellAt(1,1).firstCursorPosition().insertText(QStringLiteral("3"));

            // Qt's markdown writer sizes each column to its widest cell and writes exactly that
            // many characters -- ZERO for a column nothing was typed into. An empty CONTENT cell
            // is legal markdown, but an empty DELIMITER cell is not: the export came out as
            // "|1| ||" / "|-|-||" / "| |3||", which no parser reads as a table at all, so the
            // whole thing rendered in the bubble as a paragraph of literal pipes.
            //
            // Parsing the export back is therefore the assertion that matters, not the text: this
            // found zero tables before the fix.
            QTextDocument parsed;
            parsed.setMarkdown(editor.text(TextFormat::Markdown));

            auto* exported=onlyTable(parsed);
            UISE_TEST_REQUIRE(exported!=nullptr);
            UISE_TEST_CHECK_EQUAL(exported->rows(),2);
            UISE_TEST_CHECK_EQUAL(exported->columns(),3);

            auto cellText=[](QTextTable* from, int row, int column)
            {
                return from->cellAt(row,column).firstCursorPosition().block().text();
            };

            // What makes a space the right padding: markdown strips a cell's surrounding
            // whitespace, so the empty columns come back EMPTY rather than carrying a character
            // the author never typed, and the next export is identical to this one.
            UISE_TEST_CHECK_EQUAL_QSTR(cellText(exported,0,0),QStringLiteral("1"));
            UISE_TEST_CHECK(cellText(exported,0,1).isEmpty());
            UISE_TEST_CHECK(cellText(exported,0,2).isEmpty());
            UISE_TEST_CHECK(cellText(exported,1,0).isEmpty());
            UISE_TEST_CHECK_EQUAL_QSTR(cellText(exported,1,1),QStringLiteral("3"));
            UISE_TEST_CHECK(cellText(exported,1,2).isEmpty());

            // The padding goes on the export CLONE. The document the user is editing must not
            // gain characters, and their undo stack must not gain a step.
            UISE_TEST_CHECK(cellText(table,0,1).isEmpty());
            UISE_TEST_CHECK(cellText(table,0,2).isEmpty());

            // A table with nothing in it at all is the same bug at its worst -- every one of its
            // rows is written as "|||", delimiter included -- and it is one keystroke away: insert
            // a table, switch to Markdown mode.
            MessageEditor blank;
            emit blank.toolbar()->tableRequested(2,2);

            QTextDocument parsedBlank;
            parsedBlank.setMarkdown(blank.text(TextFormat::Markdown));

            auto* exportedBlank=onlyTable(parsedBlank);
            UISE_TEST_REQUIRE(exportedBlank!=nullptr);
            UISE_TEST_CHECK_EQUAL(exportedBlank->rows(),2);
            UISE_TEST_CHECK_EQUAL(exportedBlank->columns(),2);

            // A table with no empty column is untouched: its export is byte-identical with and
            // without the padding pass.
            MessageEditor full;
            emit full.toolbar()->tableRequested(2,2);
            auto* fullTable=full.textEdit()->textCursor().currentTable();
            UISE_TEST_REQUIRE(fullTable!=nullptr);
            fullTable->cellAt(0,0).firstCursorPosition().insertText(QStringLiteral("a"));
            fullTable->cellAt(1,1).firstCursorPosition().insertText(QStringLiteral("d"));
            UISE_TEST_CHECK(full.text(TextFormat::Markdown)
                                .contains(QStringLiteral("|a| |\n|-|-|\n| |d|")));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestInsertedTableWidthIsConfigurable)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            // 95, not 100: a 100% table lands at exactly the viewport width with no slack, so
            // any later pixel (a vertical scrollbar appearing, host border/padding) raises a
            // horizontal scrollbar under it.
            UISE_TEST_CHECK_EQUAL(editor.insertedTableWidthPercent(),
                                  AbstractMessageEditor::DefaultInsertedTableWidthPercent);
            UISE_TEST_CHECK(AbstractMessageEditor::DefaultInsertedTableWidthPercent<100);

            editor.setInsertedTableWidthPercent(60);
            emit editor.toolbar()->tableRequested(2,3);
            auto* narrow=editor.textEdit()->textCursor().currentTable();
            UISE_TEST_REQUIRE(narrow!=nullptr);
            UISE_TEST_CHECK(narrow->format().width().type()==QTextLength::PercentageLength);
            UISE_TEST_CHECK_EQUAL(static_cast<int>(narrow->format().width().rawValue()),60);

            // Above 100 the table would overflow the text area with no way to scroll to it.
            editor.clear();
            editor.setInsertedTableWidthPercent(150);
            emit editor.toolbar()->tableRequested(2,2);
            auto* clamped=editor.textEdit()->textCursor().currentTable();
            UISE_TEST_REQUIRE(clamped!=nullptr);
            UISE_TEST_CHECK_EQUAL(static_cast<int>(clamped->format().width().rawValue()),100);

            // 0 opts into Qt's own content sizing -- no width property set at all.
            editor.clear();
            editor.setInsertedTableWidthPercent(0);
            emit editor.toolbar()->tableRequested(2,2);
            auto* sized=editor.textEdit()->textCursor().currentTable();
            UISE_TEST_REQUIRE(sized!=nullptr);
            UISE_TEST_CHECK(sized->format().width().type()!=QTextLength::PercentageLength);

            // The border format is still applied whatever the width -- an unbordered table is
            // invisible regardless of how wide it is.
            UISE_TEST_CHECK(sized->format().border()>0);
            UISE_TEST_CHECK(!sized->format().borderCollapse());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestTableRowsAndColumnsEditableInPlace)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            emit editor.toolbar()->tableRequested(2,2);

            auto* textEdit=editor.textEdit();
            auto* table=textEdit->textCursor().currentTable();
            UISE_TEST_REQUIRE(table!=nullptr);
            UISE_TEST_CHECK_EQUAL(table->rows(),2);
            UISE_TEST_CHECK_EQUAL(table->columns(),2);

            // Growing in place is what covers every size the fixed presets do not -- the
            // dimensions never have to be known before the table is created.
            emit editor.toolbar()->tableActionRequested(MessageEditorTableAction::InsertRowBelow);
            emit editor.toolbar()->tableActionRequested(MessageEditorTableAction::InsertColumnRight);
            UISE_TEST_CHECK_EQUAL(table->rows(),3);
            UISE_TEST_CHECK_EQUAL(table->columns(),3);

            emit editor.toolbar()->tableActionRequested(MessageEditorTableAction::InsertRowAbove);
            emit editor.toolbar()->tableActionRequested(MessageEditorTableAction::InsertColumnLeft);
            UISE_TEST_CHECK_EQUAL(table->rows(),4);
            UISE_TEST_CHECK_EQUAL(table->columns(),4);

            emit editor.toolbar()->tableActionRequested(MessageEditorTableAction::RemoveRow);
            UISE_TEST_CHECK_EQUAL(table->rows(),3);
            emit editor.toolbar()->tableActionRequested(MessageEditorTableAction::RemoveColumn);
            UISE_TEST_CHECK_EQUAL(table->columns(),3);

            // ...and the whole table goes in one action, without whittling it down row by row.
            emit editor.toolbar()->tableActionRequested(MessageEditorTableAction::RemoveTable);
            UISE_TEST_CHECK(textEdit->textCursor().currentTable()==nullptr);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestTableActionsGatedOnBeingInsideATable)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setExpanded(true);
            editor.loadText(QStringLiteral("plain text"),TextFormat::Plain);

            // Outside a table the edits are meaningless: the state says so, and applying one
            // anyway must be a no-op rather than a crash -- a host may wire the signal itself.
            UISE_TEST_CHECK(!editor.toolbar()->formatState().insideTable);
            emit editor.toolbar()->tableActionRequested(MessageEditorTableAction::RemoveRow);
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Plain),QStringLiteral("plain text"));

            editor.clear();
            emit editor.toolbar()->tableRequested(2,2);
            UISE_TEST_CHECK(editor.toolbar()->formatState().insideTable);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestRemovingLastRowRemovesTheWholeTable)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            emit editor.toolbar()->tableRequested(1,2);

            auto* textEdit=editor.textEdit();
            UISE_TEST_REQUIRE(textEdit->textCursor().currentTable()!=nullptr);

            // Qt keeps a 0-row table in the document as an invisible husk the caret can still
            // enter, so deleting the only row has to take the table with it.
            emit editor.toolbar()->tableActionRequested(MessageEditorTableAction::RemoveRow);
            UISE_TEST_CHECK(textEdit->textCursor().currentTable()==nullptr);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestTabNavigatesTableCells)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            emit editor.toolbar()->tableRequested(2,2);

            auto* textEdit=editor.textEdit();
            auto* table=textEdit->textCursor().currentTable();
            UISE_TEST_REQUIRE(table!=nullptr);

            auto cellAt=[table,textEdit]()
            {
                auto cell=table->cellAt(textEdit->textCursor());
                return std::make_pair(cell.row(),cell.column());
            };

            UISE_TEST_CHECK(cellAt()==std::make_pair(0,0));

            // Qt itself has no NextCell/PreviousCell key handling anywhere (verified against
            // QWidgetTextControl and QTextEdit), so without EnhancedTextEdit's own handler Tab
            // would just insert a tab character and leave the caret in cell (0,0).
            QKeyEvent tab(QEvent::KeyPress,Qt::Key_Tab,Qt::NoModifier);
            QApplication::sendEvent(textEdit,&tab);
            UISE_TEST_CHECK(cellAt()==std::make_pair(0,1));

            QKeyEvent backtab(QEvent::KeyPress,Qt::Key_Backtab,Qt::ShiftModifier);
            QApplication::sendEvent(textEdit,&backtab);
            UISE_TEST_CHECK(cellAt()==std::make_pair(0,0));

            // At the first cell there is nowhere back to go: movePosition() fails and the caret
            // stays put rather than wrapping or leaving the table.
            QApplication::sendEvent(textEdit,&backtab);
            UISE_TEST_CHECK(cellAt()==std::make_pair(0,0));
        }
    );
}


BOOST_AUTO_TEST_CASE(TestTabNeverInsertsTabCharacter)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.loadText(QStringLiteral("plain"),TextFormat::Plain);

            auto* textEdit=editor.textEdit();
            UISE_TEST_REQUIRE(textEdit->textCursor().currentTable()==nullptr);

            // The whole point of the change. A literal tab reaching the document is what made a
            // leading Tab render as an indented CODE block in the chat bubble, and a mid-line one
            // collapse to a single space -- so Tab is consumed outside a table too, never
            // falling through to QTextEdit's own "insert a tab character" handling.
            pressTab(editor);
            UISE_TEST_CHECK(!editor.text(TextFormat::Plain).contains(QChar('\t')));

            pressTab(editor,true);
            UISE_TEST_CHECK(!editor.text(TextFormat::Plain).contains(QChar('\t')));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestTabCompletesMentionQueryInsteadOfIndenting)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            auto cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("hi @eri"));
            editor.textEdit()->setTextCursor(cursor);
            UISE_TEST_REQUIRE(editor.textEdit()->mentionQueryAtCursor().isActive);

            QSignalSpy completionSpy(&editor,&AbstractMessageEditor::mentionCompletionRequested);

            pressTab(editor);

            UISE_TEST_REQUIRE_EQUAL(completionSpy.count(),1);
            UISE_TEST_CHECK_EQUAL_QSTR(completionSpy.at(0).at(0).toString(),QStringLiteral("eri"));

            // Neither an indent step nor a literal tab character reached the document -- Tab was
            // fully consumed by the completion gesture, same as every other Tab branch.
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Plain).trimmed(),QStringLiteral("hi @eri"));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestTabOutsideMentionQueryStillIndents)
{
    // Regression guard: Tab's ORDINARY meaning (the indent gesture) must be untouched when no
    // mention query is active -- the new branch is checked first but must fall through cleanly.
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            auto cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("hi there"));
            editor.textEdit()->setTextCursor(cursor);
            UISE_TEST_REQUIRE(!editor.textEdit()->mentionQueryAtCursor().isActive);

            QSignalSpy completionSpy(&editor,&AbstractMessageEditor::mentionCompletionRequested);
            pressTab(editor);

            UISE_TEST_CHECK_EQUAL(completionSpy.count(),0);
            UISE_TEST_CHECK(editor.text(TextFormat::Plain).contains(QChar(0x00a0))); // NBSP indent
        }
    );
}

BOOST_AUTO_TEST_CASE(TestTabInsideTableStillNavigatesCells)
{
    // Regression guard for the doc comment's own claim: mentionQueryAtCursor() already excludes
    // being inside a table, so the new completion branch must never intercept table-cell Tab
    // navigation even though it is checked first.
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            auto cursor=editor.textEdit()->textCursor();
            cursor.insertTable(2,2);
            editor.textEdit()->setTextCursor(cursor);
            UISE_TEST_REQUIRE(editor.textEdit()->textCursor().currentTable()!=nullptr);
            UISE_TEST_REQUIRE(!editor.textEdit()->mentionQueryAtCursor().isActive);

            const auto before=editor.textEdit()->textCursor().position();
            QSignalSpy completionSpy(&editor,&AbstractMessageEditor::mentionCompletionRequested);
            pressTab(editor);

            UISE_TEST_CHECK_EQUAL(completionSpy.count(),0);
            UISE_TEST_CHECK(editor.textEdit()->textCursor().position()!=before);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestTabIndentsParagraphWithNoBreakSpaces)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.loadText(QStringLiteral("hello"),TextFormat::Plain);
            placeCaret(editor,0);

            pressTab(editor);
            UISE_TEST_CHECK(editor.text(TextFormat::Plain).startsWith(
                QString(MessageEditor::DefaultParagraphIndentSpaces,NoBreakSpace)));

            // Steps stack.
            pressTab(editor);
            UISE_TEST_CHECK(editor.text(TextFormat::Plain).startsWith(
                QString(2*MessageEditor::DefaultParagraphIndentSpaces,NoBreakSpace)));

            pressTab(editor,true);
            UISE_TEST_CHECK(editor.text(TextFormat::Plain).startsWith(
                QString(MessageEditor::DefaultParagraphIndentSpaces,NoBreakSpace)));

            // An outdent past zero removes only indentation it could have added, never the
            // line's own first characters.
            pressTab(editor,true);
            pressTab(editor,true);
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Plain),QStringLiteral("hello"));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestTabInsertsAtCaretNotLineStart)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.loadText(QStringLiteral("alpha beta"),TextFormat::Plain);
            placeCaret(editor,0,5);

            // Tab is a "widen the gap here" gesture as much as a "shift this line right" one, so
            // pressed mid-sentence it has to act mid-sentence.
            pressTab(editor);

            // Local, not inline in the macro: UISE_TEST_CHECK_EQUAL_QSTR appends ".toStdString()"
            // to its argument, which would bind to the last operand of a "+" expression alone.
            const auto expected=QStringLiteral("alpha")
                +QString(MessageEditor::DefaultParagraphIndentSpaces,NoBreakSpace)
                +QStringLiteral(" beta");
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Plain),expected);
            UISE_TEST_CHECK(!editor.text(TextFormat::Plain).startsWith(NoBreakSpace));

            // The caret follows what it inserted, so typing continues after the gap.
            UISE_TEST_CHECK_EQUAL(editor.textEdit()->textCursor().position(),
                                  5+MessageEditor::DefaultParagraphIndentSpaces);

            // Outdent is the exact inverse: it takes back only no-break spaces sitting directly
            // behind the caret, never the line's real characters.
            pressTab(editor,true);
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Plain),
                                       QStringLiteral("alpha beta"));
            pressTab(editor,true);
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Plain),
                                       QStringLiteral("alpha beta"));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestPlainTextExportPreservesNoBreakSpaceIndent)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Plaintext);
            editor.loadText(QStringLiteral("alpha"),TextFormat::Plain);
            placeCaret(editor,0,0);
            pressTab(editor);

            // The export boundary, and a trap worth a test of its own: QTextDocument::toPlainText()
            // is DOCUMENTED to replace U+00A0 with an ordinary space. Reaching for it here would
            // hand the caller four leading ORDINARY spaces -- markdown's indented-code-block
            // syntax, i.e. the very bug the no-break space exists to avoid -- silently, and in
            // Plaintext mode, which is the mode a real composer runs in.
            UISE_TEST_CHECK(editor.text(TextFormat::Plain).startsWith(
                QString(MessageEditor::DefaultParagraphIndentSpaces,NoBreakSpace)));
            UISE_TEST_CHECK(!editor.text(TextFormat::Plain).startsWith(QStringLiteral("    ")));

            // ...while still normalizing block separators, which is the whole reason toRawText()
            // is not a drop-in replacement for toPlainText().
            editor.loadText(QStringLiteral("one\ntwo"),TextFormat::Plain);
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Plain),
                                       QStringLiteral("one\ntwo"));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestParagraphIndentSurvivesMarkdownAsOrdinaryText)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.loadText(QStringLiteral("hello"),TextFormat::Plain);
            placeCaret(editor,0);
            pressTab(editor);

            // The reason for U+00A0 rather than ordinary spaces, asserted rather than described:
            // four leading ORDINARY spaces are markdown's indented-code-block syntax, so the
            // exported markdown must carry no such run. A no-break space has no markdown meaning
            // and is not whitespace for CommonMark's indentation rules.
            const auto markdown=editor.text(TextFormat::Markdown);
            UISE_TEST_CHECK(markdown.contains(NoBreakSpace));
            UISE_TEST_CHECK(!markdown.startsWith(QStringLiteral("    ")));
            UISE_TEST_CHECK(!markdown.startsWith(QChar('\t')));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestTabOnSelectionBlockquotesParagraphs)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.loadText(QStringLiteral("one\n\ntwo"),TextFormat::Markdown);

            auto* document=editor.textEdit()->document();
            UISE_TEST_REQUIRE(document->blockCount()>=2);

            selectBlocks(editor,0,document->blockCount()-1);
            pressTab(editor);

            // Markdown has exactly one portable way to indent a run of paragraphs, and
            // BlockQuoteLevel is what round-trips as it.
            for (auto block=document->begin(); block!=document->end(); block=block.next())
            {
                UISE_TEST_CHECK_EQUAL(
                    block.blockFormat().intProperty(QTextFormat::BlockQuoteLevel),1);
            }
            UISE_TEST_CHECK(editor.text(TextFormat::Markdown).contains(QStringLiteral("> one")));

            selectBlocks(editor,0,document->blockCount()-1);
            pressTab(editor,true);

            // clearProperty(), not a zero value: qtextmarkdownwriter tests hasProperty(), so a
            // present-but-zero level would still export a "> " prefix.
            for (auto block=document->begin(); block!=document->end(); block=block.next())
            {
                UISE_TEST_CHECK(
                    !block.blockFormat().hasProperty(QTextFormat::BlockQuoteLevel));
            }
            UISE_TEST_CHECK(!editor.text(TextFormat::Markdown).contains(QChar('>')));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestBlockquoteIsVisiblyIndented)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.loadText(QStringLiteral("quote me"),TextFormat::Plain);

            auto blockFormat=[&editor]()
            {
                return editor.textEdit()->document()->firstBlock().blockFormat();
            };
            UISE_TEST_CHECK_EQUAL(static_cast<int>(blockFormat().leftMargin()),0);

            emit editor.toolbar()->blockquoteRequested(true);

            // QTextFormat::BlockQuoteLevel on its own draws NOTHING -- it is export metadata that
            // qtextmarkdownwriter reads, and Qt's layout ignores it. Setting only the property is
            // why a blockquote applied here used to have no visual effect at all, while the same
            // document reloaded from markdown came back indented.
            UISE_TEST_CHECK_EQUAL(static_cast<int>(blockFormat().leftMargin()),
                                  static_cast<int>(MessageEditor::DefaultBlockquoteIndent));
            UISE_TEST_CHECK_EQUAL(blockFormat().intProperty(QTextFormat::BlockQuoteLevel),1);
            UISE_TEST_CHECK(editor.text(TextFormat::Markdown).contains(QStringLiteral("> quote me")));

            emit editor.toolbar()->blockquoteRequested(false);
            UISE_TEST_CHECK_EQUAL(static_cast<int>(blockFormat().leftMargin()),0);
            UISE_TEST_CHECK(!blockFormat().hasProperty(QTextFormat::BlockQuoteLevel));
        }
    );
}

namespace {

int ruleCount(const QTextDocument* document)
{
    int count=0;
    for (auto block=document->begin(); block!=document->end(); block=block.next())
    {
        if (block.blockFormat().hasProperty(QTextFormat::BlockTrailingHorizontalRulerWidth))
        {
            ++count;
        }
    }
    return count;
}

}

BOOST_AUTO_TEST_CASE(TestHorizontalRuleInsertsOwnBlockAndExports)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.loadText(QStringLiteral("above"),TextFormat::Plain);

            auto* document=editor.textEdit()->document();
            emit editor.toolbar()->horizontalRuleRequested();

            UISE_TEST_CHECK_EQUAL(ruleCount(document),1);
            UISE_TEST_CHECK_EQUAL(document->blockCount(),3);

            // The rule's own block is left EMPTY on purpose: Qt draws the ruler along the bottom
            // edge of its block, except in an empty one where it is centred
            // (qtextdocumentlayout.cpp) -- the centred form is the one that reads as a rule
            // rather than as an underline beneath the previous line's text.
            UISE_TEST_CHECK(document->findBlockByNumber(1).text().isEmpty());

            // Caret lands BELOW the rule on a block that did not inherit the property, so the
            // next thing typed is ordinary text and not a second rule.
            UISE_TEST_CHECK_EQUAL(editor.textEdit()->textCursor().blockNumber(),2);
            UISE_TEST_CHECK(!editor.textEdit()->textCursor().blockFormat()
                                 .hasProperty(QTextFormat::BlockTrailingHorizontalRulerWidth));

            editor.textEdit()->textCursor().insertText(QStringLiteral("below"));
            UISE_TEST_CHECK_EQUAL(ruleCount(document),1);
            UISE_TEST_CHECK(editor.text(TextFormat::Markdown).contains(QStringLiteral("- - -")));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestHorizontalRuleIsOneUndoableAction)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.loadText(QStringLiteral("above"),TextFormat::Plain);

            const auto markdownBefore=editor.text(TextFormat::Markdown);
            emit editor.toolbar()->horizontalRuleRequested();
            UISE_TEST_REQUIRE(ruleCount(editor.textEdit()->document())==1);

            // Deliberately asserted as behaviour rather than as a step count:
            // QTextDocument::availableUndoSteps() counts RAW undo items, not user-visible
            // actions (measured -- this grouped three-edit action reports four of them). What
            // begin/endEditBlock actually buys is that ONE undo takes the whole rule back out,
            // and that is what a user would notice if it broke.
            editor.textEdit()->undo();
            UISE_TEST_CHECK_EQUAL(ruleCount(editor.textEdit()->document()),0);
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Markdown),markdownBefore);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestHorizontalRuleDoesNotInheritSurroundingBlock)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.loadText(QStringLiteral("- alpha\n- beta\n"),TextFormat::Markdown);

            placeCaret(editor,1);
            auto cursor=editor.textEdit()->textCursor();
            cursor.movePosition(QTextCursor::EndOfBlock);
            editor.textEdit()->setTextCursor(cursor);

            emit editor.toolbar()->horizontalRuleRequested();

            // A fresh QTextBlockFormat, never a copy of the caret's own: inherited, the rule
            // would arrive as a list ITEM, complete with bullet and indent. List membership
            // travels in the block format's object index, so starting clean drops it too.
            const auto rule=editor.textEdit()->document()->findBlockByNumber(2);
            UISE_TEST_REQUIRE(rule.blockFormat()
                                  .hasProperty(QTextFormat::BlockTrailingHorizontalRulerWidth));
            UISE_TEST_CHECK(rule.textList()==nullptr);
            UISE_TEST_CHECK_EQUAL(rule.blockFormat().indent(),0);
            UISE_TEST_CHECK_EQUAL(static_cast<int>(rule.blockFormat().leftMargin()),0);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestHorizontalRuleButtonIsGreyedOutsideWysiwyg)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            auto* toolbar=editor.toolbar();

            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            UISE_TEST_CHECK(toolbar->isButtonEnabled(MessageEditorToolbarButton::HorizontalRule));

            // Formatting is WYSIWYG-only (Stage 5a), and the rule button has to be in that set
            // like every other block insert -- the enum-ordered FormattingButtons table is easy
            // to extend the enum without.
            editor.setMessageEditingMode(MessageEditingMode::Markdown);
            UISE_TEST_CHECK(!toolbar->isButtonEnabled(MessageEditorToolbarButton::HorizontalRule));

            editor.setMessageEditingMode(MessageEditingMode::Plaintext);
            UISE_TEST_CHECK(!toolbar->isButtonEnabled(MessageEditorToolbarButton::HorizontalRule));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestBlockquoteColorPaintsWithoutTouchingDocument)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.loadText(QStringLiteral("plain\n\nquote me"),TextFormat::Markdown);

            auto* textEdit=editor.textEdit();
            auto* document=textEdit->document();
            UISE_TEST_REQUIRE(document->blockCount()>=2);

            const auto quotedIndex=document->blockCount()-1;
            placeCaret(editor,quotedIndex);

            const auto markdownBefore=editor.text(TextFormat::Markdown);
            const auto undoStepsBefore=document->availableUndoSteps();

            textEdit->setBlockquoteColor(QColor(0x66,0x66,0x66));
            emit editor.toolbar()->blockquoteRequested(true);

            auto painted=[document](int index)
            {
                const auto formats=document->findBlockByNumber(index).layout()->formats();
                return formats.isEmpty() ? QColor() : formats.first().format.foreground().color();
            };

            // The colour lands as a LAYOUT format...
            UISE_TEST_CHECK(painted(quotedIndex)==QColor(0x66,0x66,0x66));
            UISE_TEST_CHECK(!painted(0).isValid());

            // ...and nowhere else. All three measured, because all three are what make colouring
            // safe here at all: the document's own char formats stay clean, so nothing is baked
            // in and frozen at the theme it was typed in; the exported message carries no colour;
            // and the user's undo history gains no invisible entries.
            const auto quoted=document->findBlockByNumber(quotedIndex);
            UISE_TEST_CHECK(!quoted.begin().fragment().charFormat()
                                .hasProperty(QTextFormat::ForegroundBrush));
            UISE_TEST_CHECK(!editor.text(TextFormat::Html).contains(QStringLiteral("#666666")));

            // One undo step for the blockquote itself -- the real edit -- and not one more.
            UISE_TEST_CHECK_EQUAL(document->availableUndoSteps(),undoStepsBefore+1);

            // A theme switch recolours with no document edit whatsoever.
            const auto markdownQuoted=editor.text(TextFormat::Markdown);
            const auto undoStepsQuoted=document->availableUndoSteps();
            textEdit->setBlockquoteColor(QColor(0xBB,0xBB,0xBB));
            UISE_TEST_CHECK(painted(quotedIndex)==QColor(0xBB,0xBB,0xBB));
            UISE_TEST_CHECK_EQUAL(document->availableUndoSteps(),undoStepsQuoted);
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Markdown),markdownQuoted);

            // Unquoting drops the colour with it.
            emit editor.toolbar()->blockquoteRequested(false);
            UISE_TEST_CHECK(!painted(quotedIndex).isValid());
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Markdown),markdownBefore);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestBlockquoteColorIsInertUntilStyled)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.loadText(QStringLiteral("quote me"),TextFormat::Plain);

            // The default is an INVALID colour, which is what a host shipping no stylesheet gets:
            // quoted text stays in the ordinary text colour and the indent alone marks the quote.
            // Anything else would hardcode a colour that may be invisible on the host's own
            // background.
            UISE_TEST_CHECK(!editor.textEdit()->blockquoteColor().isValid());

            emit editor.toolbar()->blockquoteRequested(true);
            const auto formats=editor.textEdit()->document()->firstBlock().layout()->formats();
            UISE_TEST_CHECK(formats.isEmpty());

            // ...but the indent is still applied, so the quote is never invisible.
            UISE_TEST_CHECK_EQUAL(
                static_cast<int>(editor.textEdit()->document()->firstBlock()
                                     .blockFormat().leftMargin()),
                static_cast<int>(MessageEditor::DefaultBlockquoteIndent));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestBlockquoteIndentSurvivesMarkdownRoundTrip)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);

            // Qt's markdown importer hardcodes a flat 40px per level plus a 40px RIGHT margin
            // (qtextmarkdownimporter.cpp). Left alone that is a second, wider rendering of the
            // same construct, which is what "switch to markdown and back and the indent changes"
            // actually was. normalizeBlockquoteIndent() re-indents on the way in.
            editor.loadText(QStringLiteral("> quoted line\n"),TextFormat::Markdown);

            const auto blockFormat=editor.textEdit()->document()->firstBlock().blockFormat();
            UISE_TEST_CHECK_EQUAL(blockFormat.intProperty(QTextFormat::BlockQuoteLevel),1);
            UISE_TEST_CHECK_EQUAL(static_cast<int>(blockFormat.leftMargin()),
                                  static_cast<int>(MessageEditor::DefaultBlockquoteIndent));

            // The right margin only narrows a composer, so it is dropped rather than mirrored.
            UISE_TEST_CHECK_EQUAL(static_cast<int>(blockFormat.rightMargin()),0);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestBlockquoteIndentMatchesListIndentWidth)
{
    // A quote and a list at the same depth must line up, in the composer and in the bubble alike.
    // Three constants say so independently -- these two, and the "margin-left" in the blockquote
    // rule of resources/style/messagetext.css, which no test can reach. Keep all three in step.
    UISE_TEST_CHECK_EQUAL(static_cast<int>(MessageEditor::DefaultBlockquoteIndent),
                          static_cast<int>(EnhancedTextEdit::DefaultListIndentWidth));
}

BOOST_AUTO_TEST_CASE(TestTabStepsBlockquoteIndentPerLevel)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.loadText(QStringLiteral("one\n\ntwo"),TextFormat::Markdown);

            auto* document=editor.textEdit()->document();
            selectBlocks(editor,0,document->blockCount()-1);
            pressTab(editor);
            UISE_TEST_CHECK_EQUAL(static_cast<int>(document->firstBlock().blockFormat().leftMargin()),
                                  static_cast<int>(MessageEditor::DefaultBlockquoteIndent));

            selectBlocks(editor,0,document->blockCount()-1);
            pressTab(editor);
            UISE_TEST_CHECK_EQUAL(static_cast<int>(document->firstBlock().blockFormat().leftMargin()),
                                  static_cast<int>(2*MessageEditor::DefaultBlockquoteIndent));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestTabStepsListLevel)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.loadText(QStringLiteral("- alpha\n- beta\n"),TextFormat::Markdown);
            placeCaret(editor,1);

            auto* list=editor.textEdit()->textCursor().currentList();
            UISE_TEST_REQUIRE(list!=nullptr);
            UISE_TEST_CHECK_EQUAL(list->format().indent(),1);

            pressTab(editor);
            UISE_TEST_CHECK_EQUAL(
                editor.textEdit()->textCursor().currentList()->format().indent(),2);

            pressTab(editor,true);
            UISE_TEST_CHECK_EQUAL(
                editor.textEdit()->textCursor().currentList()->format().indent(),1);

            // Stepping out of level 1 leaves the list entirely rather than leaving an indent-0
            // list, which Qt renders with no marker and which nothing can step back into.
            pressTab(editor,true);
            UISE_TEST_CHECK(editor.textEdit()->textCursor().currentList()==nullptr);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestOrderedListNumberingSurvivesMultiItemIndent)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.loadText(QStringLiteral("1. alpha\n2. beta\n3. gamma\n"),TextFormat::Markdown);

            auto* document=editor.textEdit()->document();
            selectBlocks(editor,0,document->blockCount()-1);
            pressTab(editor);

            // Measured, and the reason stepListLevel() groups a contiguous run of items into ONE
            // new QTextList: QTextCursor::createList() builds a fresh list object per call and an
            // ordered list restarts at 1 for each, so re-leveling item by item exports
            // "1. 1. 1.". A bullet list hides this completely.
            const auto markdown=editor.text(TextFormat::Markdown);
            UISE_TEST_CHECK(markdown.contains(QStringLiteral("2.")));
            UISE_TEST_CHECK(markdown.contains(QStringLiteral("3.")));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestOrderedListNumberingRestoredOnOutdent)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.loadText(QStringLiteral("1. alpha\n2. beta\n3. gamma\n"),TextFormat::Markdown);

            placeCaret(editor,1);
            pressTab(editor);            // nest "beta"
            placeCaret(editor,1);
            pressTab(editor,true);       // and put it straight back

            // The reported bug: the outdent used to drop "beta" into a list of ITS OWN at level 1,
            // so the editor drew "1. alpha / 1. beta / 2. gamma" while the bubble showed 1/2/3
            // (md4c merges adjacent same-level items on render, which is what hid it). Joining the
            // neighbouring list instead renumbers positionally -- measured.
            UISE_TEST_CHECK(listOf(editor,0)==listOf(editor,1));
            UISE_TEST_CHECK(listOf(editor,1)==listOf(editor,2));
            UISE_TEST_CHECK(itemMarker(editor,1).startsWith(QStringLiteral("2")));
            UISE_TEST_CHECK(itemMarker(editor,2).startsWith(QStringLiteral("3")));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestIndentingSiblingsOneAtATimeJoinsOneList)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.loadText(QStringLiteral("1. alpha\n2. beta\n3. gamma\n"),TextFormat::Markdown);

            // Same defect a level down: nesting two siblings in separate keystrokes used to build
            // two one-item lists, both numbered "1.".
            placeCaret(editor,2);
            pressTab(editor);
            placeCaret(editor,1);
            pressTab(editor);

            UISE_TEST_CHECK(listOf(editor,1)==listOf(editor,2));
            UISE_TEST_CHECK(itemMarker(editor,2).startsWith(QStringLiteral("2")));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestListLevelStepJoinsOnlyMatchingStyle)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.loadText(QStringLiteral("- alpha\n- beta\n"),TextFormat::Markdown);

            placeCaret(editor,1);
            pressTab(editor);

            // A neighbour is only joined when its style matches too, so a bullet item can never be
            // absorbed into an ordered list (or the reverse) by a level step.
            UISE_TEST_REQUIRE(listOf(editor,1)!=nullptr);
            UISE_TEST_CHECK_EQUAL(static_cast<int>(listOf(editor,1)->format().style()),
                                  static_cast<int>(QTextListFormat::ListDisc));
            UISE_TEST_CHECK_EQUAL(listOf(editor,1)->format().indent(),2);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestMarkdownModeTabIndentsListSource)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Markdown);
            editor.loadText(QStringLiteral("- alpha\n- beta"),TextFormat::Markdown);
            placeCaret(editor,1);

            // In Markdown mode the document holds SOURCE, so a nesting step is a source edit:
            // markdown spells nesting with leading spaces, and those are real spaces on purpose.
            pressTab(editor);
            UISE_TEST_CHECK(editor.text(TextFormat::Markdown).contains(
                QStringLiteral("\n  - beta")));

            pressTab(editor,true);
            UISE_TEST_CHECK(editor.text(TextFormat::Markdown).contains(
                QStringLiteral("\n- beta")));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestMarkdownModeTabOnSelectionAddsQuotePrefix)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Markdown);
            editor.loadText(QStringLiteral("one\ntwo"),TextFormat::Markdown);

            selectBlocks(editor,0,1);
            pressTab(editor);
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Markdown),
                                       QStringLiteral("> one\n> two"));

            selectBlocks(editor,0,1);
            pressTab(editor,true);
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Markdown),
                                       QStringLiteral("one\ntwo"));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestPlaintextModeTabNeverAddsMarkup)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Plaintext);
            editor.loadText(QStringLiteral("- alpha\n- beta"),TextFormat::Plain);

            // Plaintext mode's whole definition is that nothing in the document carries markup
            // meaning: a leading "- " is a hyphen, not a list. So neither the list branch nor the
            // blockquote branch may fire here -- only literal indent characters.
            placeCaret(editor,0);
            pressTab(editor);
            UISE_TEST_CHECK(editor.text(TextFormat::Plain).startsWith(
                QString(MessageEditor::DefaultParagraphIndentSpaces,NoBreakSpace)));

            selectBlocks(editor,0,1);
            pressTab(editor);
            UISE_TEST_CHECK(!editor.text(TextFormat::Plain).contains(QChar('>')));

            // With no blockquote to fall back on, a selected run of lines has to be indented
            // line by line here or not at all.
            const auto lines=editor.text(TextFormat::Plain).split(QChar('\n'));
            UISE_TEST_REQUIRE(lines.size()==2);
            UISE_TEST_CHECK(lines.at(1).startsWith(NoBreakSpace));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestParagraphIndentSpacesConfigurable)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            UISE_TEST_CHECK_EQUAL(editor.paragraphIndentSpaces(),
                                  MessageEditor::DefaultParagraphIndentSpaces);

            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.setParagraphIndentSpaces(2);
            editor.loadText(QStringLiteral("hello"),TextFormat::Plain);
            placeCaret(editor,0);
            pressTab(editor);

            UISE_TEST_CHECK(editor.text(TextFormat::Plain).startsWith(QString(2,NoBreakSpace)));
            UISE_TEST_CHECK(!editor.text(TextFormat::Plain).startsWith(QString(3,NoBreakSpace)));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestTabStopDistanceIsFontRelative)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            EnhancedTextEdit textEdit;

            // Qt's own default is a flat 80px that ignores the font entirely -- at this widget's
            // space width that is over twenty spaces per tab, which is what made one pasted tab
            // push the rest of the line out of view.
            const auto spaceWidth=QFontMetricsF(textEdit.font()).horizontalAdvance(QChar(' '));
            UISE_TEST_CHECK(qAbs(textEdit.tabStopDistance()
                                 -EnhancedTextEdit::DefaultTabStopSpaces*spaceWidth)<0.001);

            // QSS drives fonts here, so the ctor's one-time computation has to be redone on
            // every font change or it is stale from the first theme switch onward.
            auto font=textEdit.font();
            font.setPixelSize(40);
            textEdit.setFont(font);

            const auto grownSpace=QFontMetricsF(textEdit.font()).horizontalAdvance(QChar(' '));

            // Guards the guard: if the font had not actually changed, the check below would pass
            // against a stale tab stop and prove nothing.
            UISE_TEST_CHECK(grownSpace>spaceWidth);
            UISE_TEST_CHECK(qAbs(textEdit.tabStopDistance()
                                 -EnhancedTextEdit::DefaultTabStopSpaces*grownSpace)<0.001);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestClearFormattingStripsCharBlockAndList)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.loadText(QStringLiteral("word"),TextFormat::Plain);

            auto cursor=editor.textEdit()->textCursor();
            cursor.select(QTextCursor::Document);
            editor.textEdit()->setTextCursor(cursor);

            editor.toolbar()->button(MessageEditorToolbarButton::Bold)->click();
            editor.toolbar()->button(MessageEditorToolbarButton::BulletList)->click();

            editor.toolbar()->button(MessageEditorToolbarButton::ClearFormatting)->click();

            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Plain),QStringLiteral("word"));
            UISE_TEST_CHECK(editor.textEdit()->textCursor().currentList()==nullptr);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestChromeHiddenByDefaultCostsZeroHeight)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            UISE_TEST_CHECK(editor.expandButton()->isHidden());
            UISE_TEST_CHECK(editor.toolbar()->isHidden());
            UISE_TEST_CHECK(!editor.isExpandButtonVisible());
            UISE_TEST_CHECK(!editor.isExpanded());

            // The real guarantee: with both pieces of chrome hidden, the whole editor is exactly
            // as tall as its bare text edit -- a hidden widget is isEmpty() to a box layout, and
            // Layout::vertical()/Layout::clear() zero every margin and spacing, including the
            // nested row the expand button lives in. Comparing against the embedded text edit,
            // not against a second MessageEditor (which would be the same structure and so prove
            // nothing).
            UISE_TEST_CHECK_EQUAL(editor.sizeHint().height(),editor.textEdit()->sizeHint().height());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestExpandTogglesToolbarAndScrollbar)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setExpandButtonVisible(true);
            UISE_TEST_CHECK(!editor.expandButton()->isHidden());

            editor.setExpanded(true);
            UISE_TEST_CHECK(!editor.toolbar()->isHidden());
            UISE_TEST_CHECK(editor.textEdit()->verticalScrollBarPolicy()==Qt::ScrollBarAsNeeded);
            UISE_TEST_CHECK(!editor.textEdit()->isAutoResizingEnabled());

            editor.setExpanded(false);
            UISE_TEST_CHECK(editor.toolbar()->isHidden());
            UISE_TEST_CHECK(editor.textEdit()->verticalScrollBarPolicy()==Qt::ScrollBarAlwaysOff);
            UISE_TEST_CHECK(editor.textEdit()->isAutoResizingEnabled());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestExpandSuppressesSendOnEnterAndCollapseRestoresIt)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            // The default, and what a chat composer wants while collapsed: Enter sends.
            UISE_TEST_REQUIRE(editor.isFinishOnEnter());
            UISE_TEST_CHECK(editor.effectiveFinishOnEnter());
            UISE_TEST_CHECK(!editor.textEdit()->isNewLineOnEnter());

            // Expanded means "composing something longer/formatted" -- Enter is the key the user
            // now needs for a new paragraph, so it must stop sending.
            editor.setExpanded(true);
            UISE_TEST_CHECK(!editor.effectiveFinishOnEnter());
            UISE_TEST_CHECK(editor.textEdit()->isNewLineOnEnter());
            // The host's own setting is REPORTED unchanged throughout -- nothing was saved off and
            // nothing overwrote it, which is what makes the restore below free.
            UISE_TEST_CHECK(editor.isFinishOnEnter());

            editor.setExpanded(false);
            UISE_TEST_CHECK(editor.effectiveFinishOnEnter());
            UISE_TEST_CHECK(!editor.textEdit()->isNewLineOnEnter());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestCollapseDoesNotTurnSendOnEnterOnForAHostThatNeverWantedIt)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            // The file-upload dialog's comment editor and demo/messageformatting both do this:
            // Enter never sends there. Collapsing must not "restore" a behaviour the host never
            // asked for -- the rule suppresses finishOnEnter, it does not impose it.
            editor.setFinishOnEnter(false);
            UISE_TEST_CHECK(!editor.effectiveFinishOnEnter());
            UISE_TEST_CHECK(editor.textEdit()->isNewLineOnEnter());

            editor.setExpanded(true);
            UISE_TEST_CHECK(!editor.effectiveFinishOnEnter());
            UISE_TEST_CHECK(editor.textEdit()->isNewLineOnEnter());

            editor.setExpanded(false);
            UISE_TEST_CHECK(!editor.effectiveFinishOnEnter());
            UISE_TEST_CHECK(editor.textEdit()->isNewLineOnEnter());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestSetFinishOnEnterWhileExpandedTakesEffectOnCollapse)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setFinishOnEnter(false);
            editor.setExpanded(true);

            // A host changing its mind mid-expansion is recorded but cannot take effect yet --
            // expanded still wins.
            editor.setFinishOnEnter(true);
            UISE_TEST_CHECK(editor.isFinishOnEnter());
            UISE_TEST_CHECK(!editor.effectiveFinishOnEnter());
            UISE_TEST_CHECK(editor.textEdit()->isNewLineOnEnter());

            // ...and is what the collapse then lands on, rather than the value from before the
            // expansion.
            editor.setExpanded(false);
            UISE_TEST_CHECK(editor.effectiveFinishOnEnter());
            UISE_TEST_CHECK(!editor.textEdit()->isNewLineOnEnter());
        }
    );
}

namespace {

//! One Return key press into the editor's text edit, with the given modifiers.
void pressReturn(MessageEditor& editor, Qt::KeyboardModifiers modifiers=Qt::NoModifier)
{
    QKeyEvent event(QEvent::KeyPress,Qt::Key_Return,modifiers,QStringLiteral("\r"));
    QApplication::sendEvent(editor.textEdit(),&event);
}

QFrame* enterHintStrip(MessageEditor& editor)
{
    auto* strip=editor.findChild<QFrame*>("enterHintStrip");
    UISE_TEST_REQUIRE(strip!=nullptr);
    return strip;
}

} // anonymous namespace

BOOST_AUTO_TEST_CASE(TestEnterHintOffByDefaultKeepsExpandedShiftEnterSending)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            UISE_TEST_CHECK(!editor.isEnterHintEnabled());
            UISE_TEST_CHECK(!editor.isFinishOnEnterWhenExpanded());
            editor.setExpanded(true);

            QSignalSpy finished(&editor,&AbstractMessageEditor::editingFinished);

            // Unchanged behaviour for a host that did not opt in: Enter is a line break and
            // Shift+Enter still sends while expanded, and no strip ever appears.
            pressReturn(editor);
            UISE_TEST_CHECK_EQUAL(finished.count(),0);
            pressReturn(editor,Qt::ShiftModifier);
            UISE_TEST_CHECK_EQUAL(finished.count(),1);
            UISE_TEST_CHECK(!enterHintStrip(editor)->isVisibleTo(&editor));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestEnterHintExpandedNoKeySendsAndStripAppears)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setEnterHintEnabled(true);
            editor.setExpanded(true);
            QSignalSpy finished(&editor,&AbstractMessageEditor::editingFinished);

            // Built hidden: nothing to explain until a key has actually been swallowed.
            UISE_TEST_CHECK(!enterHintStrip(editor)->isVisibleTo(&editor));

            pressReturn(editor);
            UISE_TEST_CHECK(enterHintStrip(editor)->isVisibleTo(&editor));
            pressReturn(editor,Qt::ShiftModifier);
            pressReturn(editor,Qt::ControlModifier);

            // All three became line breaks and none sent.
            UISE_TEST_CHECK_EQUAL(finished.count(),0);
            UISE_TEST_CHECK_EQUAL(editor.textEdit()->document()->blockCount(),4);
            UISE_TEST_CHECK(enterHintStrip(editor)->isVisibleTo(&editor));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestEnterHintNeverShownWhileCollapsed)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setEnterHintEnabled(true);
            QSignalSpy finished(&editor,&AbstractMessageEditor::editingFinished);

            // Collapsed: ordinary rule, Enter sends and nothing is explained.
            pressReturn(editor);
            UISE_TEST_CHECK_EQUAL(finished.count(),1);
            UISE_TEST_CHECK(!enterHintStrip(editor)->isVisibleTo(&editor));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestEnterHintCollapseHidesStripAndNextExpandStartsHidden)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setEnterHintEnabled(true);
            editor.setExpanded(true);
            pressReturn(editor);
            UISE_TEST_REQUIRE(enterHintStrip(editor)->isVisibleTo(&editor));

            editor.setExpanded(false);
            UISE_TEST_CHECK(!enterHintStrip(editor)->isVisibleTo(&editor));

            // A new formatting session: hidden until the first swallowed key again.
            editor.setExpanded(true);
            UISE_TEST_CHECK(!enterHintStrip(editor)->isVisibleTo(&editor));
            pressReturn(editor);
            UISE_TEST_CHECK(enterHintStrip(editor)->isVisibleTo(&editor));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestFinishOnEnterWhenExpandedMakesExpandedBehaveLikeCollapsed)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setEnterHintEnabled(true);
            editor.setExpanded(true);
            pressReturn(editor);
            UISE_TEST_REQUIRE(enterHintStrip(editor)->isVisibleTo(&editor));

            QSignalSpy changed(&editor,&AbstractMessageEditor::finishOnEnterWhenExpandedChanged);
            QSignalSpy finished(&editor,&AbstractMessageEditor::editingFinished);

            editor.setFinishOnEnterWhenExpanded(true);
            editor.setFinishOnEnterWhenExpanded(true);
            UISE_TEST_CHECK_EQUAL(changed.count(),1);
            UISE_TEST_CHECK(editor.effectiveFinishOnEnter());
            // The strip goes with the mode and is never shown again.
            UISE_TEST_CHECK(!enterHintStrip(editor)->isVisibleTo(&editor));

            const auto blocks=editor.textEdit()->document()->blockCount();
            pressReturn(editor,Qt::ShiftModifier);
            UISE_TEST_CHECK_EQUAL(finished.count(),0);
            UISE_TEST_CHECK_EQUAL(editor.textEdit()->document()->blockCount(),blocks+1);

            pressReturn(editor);
            UISE_TEST_CHECK_EQUAL(finished.count(),1);
            UISE_TEST_CHECK(!enterHintStrip(editor)->isVisibleTo(&editor));

            // Turned off again (the user unticks the setting): the hint is back.
            editor.setFinishOnEnterWhenExpanded(false);
            UISE_TEST_CHECK_EQUAL(changed.count(),2);
            pressReturn(editor);
            UISE_TEST_CHECK_EQUAL(finished.count(),1);
            UISE_TEST_CHECK(enterHintStrip(editor)->isVisibleTo(&editor));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestEnterHintButtons)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setEnterHintEnabled(true);
            editor.setExpanded(true);

            auto* sendButton=editor.findChild<PushButton*>("enterHintSendButton");
            auto* alwaysButton=editor.findChild<PushButton*>("enterHintAlwaysButton");
            UISE_TEST_REQUIRE(sendButton!=nullptr);
            UISE_TEST_REQUIRE(alwaysButton!=nullptr);
            // Neither may take the caret/selection away from the text edit.
            UISE_TEST_CHECK(sendButton->qPushButton()->focusPolicy()==Qt::NoFocus);
            UISE_TEST_CHECK(alwaysButton->qPushButton()->focusPolicy()==Qt::NoFocus);

            QSignalSpy finished(&editor,&AbstractMessageEditor::editingFinished);
            QSignalSpy changed(&editor,&AbstractMessageEditor::finishOnEnterWhenExpandedChanged);
            QSignalSpy sendNow(&editor,&AbstractMessageEditor::enterHintSendNowClicked);

            pressReturn(editor);
            UISE_TEST_REQUIRE(enterHintStrip(editor)->isVisibleTo(&editor));
            sendButton->click();
            UISE_TEST_CHECK_EQUAL(sendNow.count(),1);
            UISE_TEST_CHECK_EQUAL(finished.count(),1);
            UISE_TEST_CHECK_EQUAL(changed.count(),0);
            UISE_TEST_CHECK(!editor.isFinishOnEnterWhenExpanded());
            UISE_TEST_CHECK(!enterHintStrip(editor)->isVisibleTo(&editor));

            pressReturn(editor);
            UISE_TEST_REQUIRE(enterHintStrip(editor)->isVisibleTo(&editor));
            alwaysButton->click();
            UISE_TEST_CHECK(editor.isFinishOnEnterWhenExpanded());
            UISE_TEST_CHECK_EQUAL(changed.count(),1);
            UISE_TEST_CHECK(!enterHintStrip(editor)->isVisibleTo(&editor));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestEnterHintCloseButtonClosesForTheSessionOnly)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setEnterHintEnabled(true);
            editor.setExpanded(true);

            auto* closeButton=editor.findChild<PushButton*>("enterHintCloseButton");
            UISE_TEST_REQUIRE(closeButton!=nullptr);
            UISE_TEST_CHECK(closeButton->qPushButton()->focusPolicy()==Qt::NoFocus);

            QSignalSpy closed(&editor,&AbstractMessageEditor::enterHintClosed);
            QSignalSpy finished(&editor,&AbstractMessageEditor::editingFinished);

            pressReturn(editor);
            UISE_TEST_REQUIRE(enterHintStrip(editor)->isVisibleTo(&editor));
            closeButton->click();
            UISE_TEST_CHECK_EQUAL(closed.count(),1);
            UISE_TEST_CHECK(!enterHintStrip(editor)->isVisibleTo(&editor));

            // Closed for the rest of this formatting session: the next Enter is a plain line
            // break, it neither sends nor brings the strip back, and nothing more is reported.
            const auto blocks=editor.textEdit()->document()->blockCount();
            pressReturn(editor);
            pressReturn(editor,Qt::ShiftModifier);
            UISE_TEST_CHECK(!enterHintStrip(editor)->isVisibleTo(&editor));
            UISE_TEST_CHECK_EQUAL(finished.count(),0);
            UISE_TEST_CHECK_EQUAL(editor.textEdit()->document()->blockCount(),blocks+2);
            UISE_TEST_CHECK_EQUAL(closed.count(),1);

            // A new formatting session shows it again.
            editor.setExpanded(false);
            editor.setExpanded(true);
            pressReturn(editor);
            UISE_TEST_CHECK(enterHintStrip(editor)->isVisibleTo(&editor));
            closeButton->click();
            UISE_TEST_CHECK_EQUAL(closed.count(),2);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestEnterHintStripSuppressedKeepsNoKeySendsButNeverShowsStrip)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setEnterHintEnabled(true);
            editor.setExpanded(true);
            QSignalSpy finished(&editor,&AbstractMessageEditor::editingFinished);

            pressReturn(editor);
            UISE_TEST_REQUIRE(enterHintStrip(editor)->isVisibleTo(&editor));

            // Turning it on takes a showing strip down at once.
            editor.setEnterHintStripSuppressed(true);
            UISE_TEST_CHECK(!enterHintStrip(editor)->isVisibleTo(&editor));

            // Still the enter-hint mode otherwise: no key sends, every Enter is a line break.
            const auto blocks=editor.textEdit()->document()->blockCount();
            pressReturn(editor);
            pressReturn(editor,Qt::ShiftModifier);
            pressReturn(editor,Qt::ControlModifier);
            UISE_TEST_CHECK_EQUAL(finished.count(),0);
            UISE_TEST_CHECK_EQUAL(editor.textEdit()->document()->blockCount(),blocks+3);
            UISE_TEST_CHECK(!enterHintStrip(editor)->isVisibleTo(&editor));

            // Switched back on, the strip works again.
            editor.setEnterHintStripSuppressed(false);
            pressReturn(editor);
            UISE_TEST_CHECK(enterHintStrip(editor)->isVisibleTo(&editor));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestExpandedPinsHeightAtEffectiveMax)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMaxHeight(220);
            // Enough content that the collapsed, content-driven height is nowhere near the
            // ceiling -- otherwise the two states could coincide by accident.
            editor.loadText(QStringLiteral("one line"),TextFormat::Plain);

            auto* textEdit=editor.textEdit();
            UISE_TEST_CHECK(textEdit->sizePolicy().verticalPolicy()==QSizePolicy::Expanding);

            editor.setExpanded(true);

            // Expanded mode must report the ceiling as a FIXED height. sizeHint() alone would not
            // pin it -- QAbstractScrollArea installs QSizePolicy::Expanding vertically
            // (qabstractscrollarea.cpp:275), which lets a layout stretch the widget past its
            // sizeHint whenever there is leftover space, so the policy has to change too.
            UISE_TEST_CHECK_EQUAL(textEdit->sizeHint().height(),220);
            UISE_TEST_CHECK_EQUAL(textEdit->effectiveMaxHeight(),220);
            UISE_TEST_CHECK(textEdit->sizePolicy().verticalPolicy()==QSizePolicy::Fixed);

            editor.setExpanded(false);

            // Collapsing restores content-driven auto-resize and the policy QAbstractScrollArea
            // itself installed.
            UISE_TEST_CHECK(textEdit->sizePolicy().verticalPolicy()==QSizePolicy::Expanding);
            UISE_TEST_CHECK(textEdit->sizeHint().height()!=220);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestLeadingTrailingWidgetsSitInsideTheEditor)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            auto* attach=new QPushButton();
            auto* send=new QPushButton();
            attach->setFixedSize(24,24);
            send->setFixedSize(24,24);
            editor.addLeadingWidget(attach);
            editor.addTrailingWidget(send);

            // Reparented into the editor -- that is the whole point: a host's composer buttons
            // have to live under the same toolbar as the text, not beside the editor.
            UISE_TEST_CHECK(attach->parentWidget()==&editor);
            UISE_TEST_CHECK(send->parentWidget()==&editor);

            editor.resize(400,200);
            Layout::activateUpward(&editor);

            // Inline: leading | expand | text | trailing, all on one row.
            auto editorRect=editor.textEdit()->geometry();
            UISE_TEST_CHECK_LE(attach->geometry().right(),editorRect.left());
            UISE_TEST_CHECK_LE(attach->geometry().right(),editor.expandButton()->geometry().left());
            UISE_TEST_CHECK_LE(editorRect.right(),send->geometry().left());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestArrangementStacksOnMultilineAndReturnsOnlyWhenEmpty)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            auto* attach=new QPushButton();
            attach->setFixedSize(24,24);
            editor.addLeadingWidget(attach);

            UISE_TEST_CHECK(!editor.isStackedArrangement());

            editor.loadText(QStringLiteral("one line"),TextFormat::Plain);
            UISE_TEST_CHECK(!editor.isStackedArrangement());

            editor.loadText(QStringLiteral("a\nb\nc"),TextFormat::Plain);
            UISE_TEST_CHECK(editor.isStackedArrangement());

            // The asymmetry is the point: dropping back to a single line must NOT un-stack, or a
            // composer edited around the boundary would flip its own layout under the user.
            editor.loadText(QStringLiteral("short"),TextFormat::Plain);
            UISE_TEST_CHECK(editor.isStackedArrangement());

            // Only emptying it returns to inline.
            editor.loadText(QString(),TextFormat::Plain);
            UISE_TEST_CHECK(!editor.isStackedArrangement());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestTrailingGroupStacksInReverseSoSendStaysAtTheBottom)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setEmojiButtonVisible(true);

            auto* send=new QPushButton();
            send->setFixedSize(24,24);
            editor.addTrailingWidget(send);
            editor.show();

            auto* layout=qobject_cast<QBoxLayout*>(editor.trailingWidgetsFrame()->layout());
            UISE_TEST_CHECK(layout!=nullptr);

            // As a ROW the group reads left-to-right, emoji nearest the text area and Send
            // outermost, with the stretch last so the buttons pack toward the text.
            UISE_TEST_CHECK(layout->direction()==QBoxLayout::LeftToRight);
            UISE_TEST_CHECK(layout->itemAt(0)->widget()==editor.emojiButton());
            UISE_TEST_CHECK(layout->itemAt(1)->widget()==send);
            UISE_TEST_CHECK(layout->itemAt(layout->count()-1)->spacerItem()!=nullptr);

            editor.loadText(QStringLiteral("a\nb\nc"),TextFormat::Plain);
            UISE_TEST_CHECK(editor.isStackedArrangement());

            // As a COLUMN the mapping REVERSES, unlike the leading group's: TopToBottom puts the
            // group's first member (emoji) at the top and its last (Send) at the bottom, which is
            // the corner Send occupies in the row arrangement too. The stretch moves to the FRONT
            // so the pair still packs downward rather than floating to the top of the column.
            UISE_TEST_CHECK(layout->direction()==QBoxLayout::TopToBottom);
            UISE_TEST_CHECK(layout->itemAt(0)->spacerItem()!=nullptr);
            UISE_TEST_CHECK(layout->itemAt(1)->widget()==editor.emojiButton());
            UISE_TEST_CHECK(layout->itemAt(2)->widget()==send);

            // The LEADING group keeps its own direction -- the two sides are deliberately
            // opposite, and this is the assertion that says so.
            auto* leading=qobject_cast<QBoxLayout*>(editor.leadingWidgetsFrame()->layout());
            UISE_TEST_CHECK(leading!=nullptr);
            UISE_TEST_CHECK(leading->direction()==QBoxLayout::BottomToTop);

            // And the row form comes back intact, stretch included.
            editor.loadText(QString(),TextFormat::Plain);
            UISE_TEST_CHECK(!editor.isStackedArrangement());
            UISE_TEST_CHECK(layout->direction()==QBoxLayout::LeftToRight);
            UISE_TEST_CHECK(layout->itemAt(0)->widget()==editor.emojiButton());
            UISE_TEST_CHECK(layout->itemAt(1)->widget()==send);
            UISE_TEST_CHECK(layout->itemAt(layout->count()-1)->spacerItem()!=nullptr);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestExpandedAlwaysStacksSideWidgets)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            auto* attach=new QPushButton();
            attach->setFixedSize(24,24);
            editor.addLeadingWidget(attach);

            UISE_TEST_CHECK(!editor.isStackedArrangement());

            // Expanded pins the text area at its maximum height whatever it holds, so even an
            // EMPTY expanded editor must move its side widgets underneath -- otherwise they are
            // stranded beside a several-hundred-pixel-tall box.
            editor.setExpanded(true);
            UISE_TEST_CHECK(editor.isEmpty());
            UISE_TEST_CHECK(editor.isStackedArrangement());

            // Collapsing re-runs the ordinary content rule: empty editor -> back beside.
            editor.setExpanded(false);
            UISE_TEST_CHECK(!editor.isStackedArrangement());

            // With real multi-line text still present, collapsing leaves them below -- the same
            // hysteresis as typing, not a special case for the toggle.
            editor.loadText(QStringLiteral("a\nb\nc"),TextFormat::Plain);
            UISE_TEST_CHECK(editor.isStackedArrangement());
            editor.setExpanded(true);
            UISE_TEST_CHECK(editor.isStackedArrangement());
            editor.setExpanded(false);
            UISE_TEST_CHECK(editor.isStackedArrangement());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestStackedArrangementTurnsSideGroupsIntoColumns)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            auto* attach=new QPushButton();
            auto* send=new QPushButton();
            attach->setFixedSize(24,24);
            send->setFixedSize(24,24);
            editor.addLeadingWidget(attach);
            editor.addTrailingWidget(send);

            auto* leadingLayout=qobject_cast<QBoxLayout*>(editor.leadingWidgetsFrame()->layout());
            auto* trailingLayout=qobject_cast<QBoxLayout*>(editor.trailingWidgetsFrame()->layout());
            UISE_TEST_REQUIRE(leadingLayout!=nullptr);
            UISE_TEST_REQUIRE(trailingLayout!=nullptr);

            UISE_TEST_CHECK(leadingLayout->direction()==QBoxLayout::LeftToRight);
            UISE_TEST_CHECK(trailingLayout->direction()==QBoxLayout::LeftToRight);

            editor.loadText(QStringLiteral("a\nb\nc\nd"),TextFormat::Plain);
            editor.resize(400,300);
            Layout::activateUpward(&editor);
            UISE_TEST_REQUIRE(editor.isStackedArrangement());

            // ONLY the two side groups change axis. BottomToTop, not TopToBottom: "the left
            // widget becomes the bottom widget".
            UISE_TEST_CHECK(leadingLayout->direction()==QBoxLayout::BottomToTop);
            UISE_TEST_CHECK(trailingLayout->direction()==QBoxLayout::BottomToTop);

            // The row itself never changes -- the frames stay either side of the text area, they
            // do not move underneath it.
            auto editorRect=editor.textEdit()->geometry();
            UISE_TEST_CHECK_LE(editor.leadingWidgetsFrame()->geometry().right(),editorRect.left());
            UISE_TEST_CHECK_GE(editor.trailingWidgetsFrame()->geometry().left(),editorRect.right());

            // Within the leading column the first-added widget is lowest, and the expand button
            // -- the group's last member -- sits above it.
            UISE_TEST_CHECK_GE(attach->geometry().top(),editor.expandButton()->geometry().top());
            UISE_TEST_CHECK_EQUAL(attach->geometry().left(),editor.expandButton()->geometry().left());

            // Back to rows once emptied.
            editor.loadText(QString(),TextFormat::Plain);
            UISE_TEST_CHECK(leadingLayout->direction()==QBoxLayout::LeftToRight);
            UISE_TEST_CHECK(trailingLayout->direction()==QBoxLayout::LeftToRight);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestExpandButtonSitsLeftOfEditor)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setExpandButtonVisible(true);
            editor.resize(400,200);
            Layout::activateUpward(&editor);

            // The button shares a row with the text edit rather than occupying one of its own:
            // it must end up to the LEFT of the editor, and vertically overlap it rather than
            // sitting entirely below it.
            auto buttonRect=editor.expandButton()->geometry();
            auto editorRect=editor.textEdit()->geometry();
            UISE_TEST_CHECK_LE(buttonRect.right(),editorRect.left());
            UISE_TEST_CHECK(buttonRect.top()<editorRect.bottom());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestAutoResizeMinimumTracksContentHeight)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            EnhancedTextEdit textEdit;
            textEdit.setAutoResizingEnabled(true);
            textEdit.setPlainText(QStringLiteral("one line"));

            const auto qtFloor=textEdit.QTextEdit::minimumSizeHint().height();

            // Qt's own floor (~90px, QAbstractScrollArea reserving room for a couple of lines
            // plus scrollbars) is far taller than one line of text, and a layout can never size a
            // widget below its minimumSizeHint -- so without this override an auto-resizing
            // editor stays frozen for its first ~5 lines. Measured before the fix: document
            // heights 23/38/53/68/83px ALL rendered at 90px.
            UISE_TEST_CHECK_EQUAL(textEdit.minimumSizeHint().height(),textEdit.sizeHint().height());
            UISE_TEST_CHECK(textEdit.minimumSizeHint().height()<qtFloor);

            // Only the HEIGHT is overridden: sizeHint() reports the widget's CURRENT width, so
            // tracking it for the width too would pin the minimum width to whatever the widget
            // happens to be and ratchet it wider forever.
            UISE_TEST_CHECK_EQUAL(textEdit.minimumSizeHint().width(),
                                  textEdit.QTextEdit::minimumSizeHint().width());

            // Growing the document must move the minimum with it.
            auto before=textEdit.minimumSizeHint().height();
            textEdit.setPlainText(QStringLiteral("a\nb\nc\nd\ne\nf\ng\nh"));
            UISE_TEST_CHECK(textEdit.minimumSizeHint().height()>before);

            // Expanded mode pins the height at effectiveMaxHeight() instead and keeps Qt's floor,
            // so a cramped host can still shrink the editor.
            textEdit.setExpandedEnabled(true);
            UISE_TEST_CHECK_EQUAL(textEdit.minimumSizeHint().height(),qtFloor);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestAutoResizingDisabledRestoresScrollbar)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            EnhancedTextEdit textEdit;
            textEdit.setAutoResizingEnabled(false);
            UISE_TEST_CHECK(textEdit.verticalScrollBarPolicy()==Qt::ScrollBarAsNeeded);
            textEdit.setAutoResizingEnabled(true);
            UISE_TEST_CHECK(textEdit.verticalScrollBarPolicy()==Qt::ScrollBarAlwaysOff);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestMaxHeightHonoursQssMaximumHeight)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            EnhancedTextEdit textEdit;
            UISE_TEST_CHECK_EQUAL(textEdit.effectiveMaxHeight(),EnhancedTextEdit::DefaultMaxHeight);

            textEdit.setMaximumHeight(200);
            UISE_TEST_CHECK_EQUAL(textEdit.effectiveMaxHeight(),200);

            textEdit.setMaximumHeight(QWIDGETSIZE_MAX);
            UISE_TEST_CHECK_EQUAL(textEdit.effectiveMaxHeight(),EnhancedTextEdit::DefaultMaxHeight);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestAutoResizeStopsAtMaxHeightAndScrolls)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            EnhancedTextEdit textEdit;
            textEdit.setAutoResizingEnabled(true);
            textEdit.setMaxHeight(120);

            // Below the ceiling the widget is sized exactly to its content and suppresses the
            // scrollbar, since there would be nothing to scroll.
            textEdit.setPlainText(QStringLiteral("one"));
            UISE_TEST_CHECK_LE(textEdit.sizeHint().height(),120);
            UISE_TEST_CHECK(textEdit.verticalScrollBarPolicy()==Qt::ScrollBarAlwaysOff);

            // Past it the height stops growing -- an auto-resizing composer that grew without
            // limit would eventually swallow its window -- and the scrollbar comes back, or
            // everything beyond the cap would be unreachable.
            QString many=QStringLiteral("x");
            for (int i=0;i<40;++i)
            {
                many+=QStringLiteral("\nx");
            }
            textEdit.setPlainText(many);
            UISE_TEST_CHECK_EQUAL(textEdit.sizeHint().height(),120);
            UISE_TEST_CHECK(textEdit.verticalScrollBarPolicy()==Qt::ScrollBarAsNeeded);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestMaxHeightPercentFollowsReferenceWidget)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            QFrame reference;
            EnhancedTextEdit textEdit;
            textEdit.setMaxHeight(180);
            textEdit.setMaxHeightPercent(40);
            textEdit.setMaxHeightReferenceWidget(&reference);

            // A tall reference raises the ceiling...
            reference.resize(600,800);
            UISE_TEST_CHECK_EQUAL(textEdit.effectiveMaxHeight(),320);

            // ...but the floor is what a short one gets: 40% of 400 is 160, below maxHeight, so
            // maxHeight wins. The percentage may only ever RAISE the ceiling, never squeeze the
            // editor down to a couple of lines on a small window.
            reference.resize(600,400);
            UISE_TEST_CHECK_EQUAL(textEdit.effectiveMaxHeight(),180);

            // A host stylesheet's own max-height still outranks the percentage entirely.
            textEdit.setMaximumHeight(120);
            UISE_TEST_CHECK_EQUAL(textEdit.effectiveMaxHeight(),120);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestToolbarButtonVisibilityDefaults)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditorToolbar toolbar;
            UISE_TEST_CHECK(!toolbar.isButtonVisible(MessageEditorToolbarButton::Link));
            UISE_TEST_CHECK(!toolbar.isButtonVisible(MessageEditorToolbarButton::RemoveLink));
            UISE_TEST_CHECK(!toolbar.isButtonVisible(MessageEditorToolbarButton::Mention));
            UISE_TEST_CHECK(toolbar.button(MessageEditorToolbarButton::Close)!=nullptr);

            toolbar.setButtonVisible(MessageEditorToolbarButton::Link,true);
            UISE_TEST_CHECK(toolbar.isButtonVisible(MessageEditorToolbarButton::Link));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestDropdownTriggersWearSelectedOptionIcon)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            Style::instance().applyStyleSheet();

            MessageEditorToolbar toolbar;

            // Asserted on the icon's NAME, not on shared_ptr identity: every icon that fails to
            // resolve comes back as the one shared m_fallbackIcon (svgiconlocator.cpp), so a
            // pointer comparison would quietly pass or fail on whether the style JSON happened to
            // load rather than on the wiring under test. The name checks the whole chain --
            // button -> alias -> messageeditor.json -> resolved icon.
            auto iconName=[](IconTextButton* btn)
            {
                auto icon=btn->svgIcon();
                return icon ? icon->name() : QString{};
            };

            auto* modeButton=toolbar.button(MessageEditorToolbarButton::Mode);
            // The trigger wears the SELECTED option's own glyph, not a static one.
            UISE_TEST_CHECK(iconName(modeButton).endsWith(QStringLiteral("wysiwyg")));
            toolbar.setMode(MessageEditingMode::Markdown);
            UISE_TEST_CHECK(iconName(modeButton).endsWith(QStringLiteral("markdown")));
            toolbar.setMode(MessageEditingMode::Plaintext);
            UISE_TEST_CHECK(iconName(modeButton).endsWith(QStringLiteral("plaintext")));

            auto* headingButton=toolbar.button(MessageEditorToolbarButton::Heading);
            UISE_TEST_CHECK(iconName(headingButton).endsWith(QStringLiteral("normalText")));
            MessageEditorFormatState state;
            state.headingLevel=2;
            toolbar.setFormatState(state);
            UISE_TEST_CHECK(iconName(headingButton).endsWith(QStringLiteral("heading2")));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestSelectableDropdownsCloseOnActivation)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditorToolbar toolbar;
            // Mode and heading are one-shot choices, so their menus close on activation like a
            // plain clickable row. The table menu's rows are already non-checkable, so
            // DropdownMenu closes it for free.
            UISE_TEST_CHECK(toolbar.modeMenu()->isCloseOnCheckableActivation());
            UISE_TEST_CHECK(toolbar.headingMenu()->isCloseOnCheckableActivation());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestToolbarStateSyncEmitsNothing)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditorToolbar toolbar;
            QSignalSpy spy(&toolbar,&MessageEditorToolbar::boldRequested);

            MessageEditorFormatState state;
            state.bold=true;
            toolbar.setFormatState(state);

            UISE_TEST_CHECK_EQUAL(spy.count(),0);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestToolbarClickedUsesStateNotButton)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditorToolbar toolbar;
            QSignalSpy spy(&toolbar,&MessageEditorToolbar::boldRequested);

            MessageEditorFormatState state;
            state.bold=true;
            toolbar.setFormatState(state);

            // The button's own checked state, not what was last requested, drives the emitted
            // value -- and IconTextButton::click()'s unconditional toggle() must not be allowed
            // to become the source of truth.
            toolbar.button(MessageEditorToolbarButton::Bold)->click();

            UISE_TEST_REQUIRE_EQUAL(spy.count(),1);
            UISE_TEST_CHECK(!spy.at(0).at(0).toBool());
            UISE_TEST_CHECK(toolbar.button(MessageEditorToolbarButton::Bold)->isChecked());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestUndoRedoButtons)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            auto* toolbar=editor.toolbar();

            // An untouched editor has an empty undo stack, so both start unavailable.
            UISE_TEST_CHECK(!toolbar->isButtonEnabled(MessageEditorToolbarButton::Undo));
            UISE_TEST_CHECK(!toolbar->isButtonEnabled(MessageEditorToolbarButton::Redo));

            // Typed through the cursor rather than loadText(): setPlainText() and friends reset
            // the document's undo stack, which is exactly what must NOT happen here.
            auto cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("hello"));
            UISE_TEST_CHECK(toolbar->isButtonEnabled(MessageEditorToolbarButton::Undo));

            toolbar->button(MessageEditorToolbarButton::Undo)->click();
            UISE_TEST_CHECK(!editor.text(TextFormat::Plain).contains(QStringLiteral("hello")));
            UISE_TEST_CHECK(toolbar->isButtonEnabled(MessageEditorToolbarButton::Redo));

            toolbar->button(MessageEditorToolbarButton::Redo)->click();
            UISE_TEST_CHECK(editor.text(TextFormat::Plain).contains(QStringLiteral("hello")));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestUndoRedoStayEnabledOutsideWysiwyg)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setExpanded(true);

            auto cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("hello"));

            editor.setMessageEditingMode(MessageEditingMode::Plaintext);

            // Undo is an EDIT, not formatting -- setFormattingEnabled(false) greys the formatting
            // half in Markdown/Plaintext mode, but must leave undo/redo alone.
            UISE_TEST_CHECK(!editor.toolbar()->isButtonEnabled(MessageEditorToolbarButton::Bold));
            UISE_TEST_CHECK(editor.toolbar()->isButtonEnabled(MessageEditorToolbarButton::Undo));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestFormattingDisabledOutsideWysiwyg)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setExpandButtonVisible(true);
            editor.setExpanded(true);

            editor.setMessageEditingMode(MessageEditingMode::Markdown);
            UISE_TEST_CHECK(!editor.toolbar()->isButtonEnabled(MessageEditorToolbarButton::Bold));
            UISE_TEST_CHECK(editor.toolbar()->isButtonEnabled(MessageEditorToolbarButton::Mode));

            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            UISE_TEST_CHECK(editor.toolbar()->isButtonEnabled(MessageEditorToolbarButton::Bold));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestContextMenuFormattingRowsOnlyInWysiwyg)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            Style::instance().applyStyleSheet();

            MessageEditor editor;
            editor.loadText(QStringLiteral("word"),TextFormat::Plain);

            std::vector<MenuItem> captured;
            editor.setContextMenuHandler(
                [&](std::vector<MenuItem>& items)
                {
                    captured=items;
                }
            );

            QMetaObject::invokeMethod(&editor,"showContextMenu",Q_ARG(QPoint,QPoint(0,0)));

            auto hasFormatting=[](const std::vector<MenuItem>& items)
            {
                for (const auto& item : items)
                {
                    if (item.id==static_cast<int>(MessageEditorMenuAction::Formatting) && !item.children.empty())
                    {
                        return true;
                    }
                }
                return false;
            };
            UISE_TEST_CHECK(hasFormatting(captured));

            captured.clear();
            editor.setMessageEditingMode(MessageEditingMode::Plaintext);
            QMetaObject::invokeMethod(&editor,"showContextMenu",Q_ARG(QPoint,QPoint(0,0)));
            UISE_TEST_CHECK(!hasFormatting(captured));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestCloseButtonLeadsOnEveryPlatform)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditorToolbar toolbar;
            auto* layout=toolbar.layout();
            UISE_TEST_REQUIRE(layout!=nullptr);

            // Close is the FIRST item on every platform -- deliberately not the brief's original
            // left-on-macOS/right-elsewhere split, so it always sits above the editor's own
            // bottom-left expand button. Asserted unconditionally: a #ifdef here would let the
            // non-macOS layout regress untested on the machine this suite usually runs on.
            UISE_TEST_CHECK_EQUAL(layout->indexOf(toolbar.button(MessageEditorToolbarButton::Close)),0);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestMessageEditorShowsLinkButtonByDefault)
{
    // Deliberately NOT a change to TestToolbarButtonVisibilityDefaults above: that test builds a
    // BARE MessageEditorToolbar, whose own ctor-default for Link is still hidden (Stage 6's
    // Mention keeps that shape). Stage 5b makes Link visible from MessageEditor's OWN ctor
    // instead -- a shipped feature, not a hidden placeholder -- so the assertion belongs on a
    // real MessageEditor, not on the toolbar in isolation.
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            UISE_TEST_CHECK(editor.toolbar()->isButtonVisible(MessageEditorToolbarButton::Link));
            // RemoveLink stays hidden until the caret is inside a link -- see
            // TestRemoveLinkButtonVisibilityTracksCaret.
            UISE_TEST_CHECK(!editor.toolbar()->isButtonVisible(MessageEditorToolbarButton::RemoveLink));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestLinkEnabledInMarkdownDisabledInPlaintext)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setExpandButtonVisible(true);
            editor.setExpanded(true);

            // Unlike every other row in FormattingButtons, Link stays enabled in Markdown mode
            // too -- inserting a literal "[title](url)" is exactly the kind of thing that mode
            // should still help with.
            editor.setMessageEditingMode(MessageEditingMode::Markdown);
            UISE_TEST_CHECK(editor.toolbar()->isButtonEnabled(MessageEditorToolbarButton::Link));
            UISE_TEST_CHECK(!editor.toolbar()->isButtonEnabled(MessageEditorToolbarButton::Bold));

            editor.setMessageEditingMode(MessageEditingMode::Plaintext);
            UISE_TEST_CHECK(!editor.toolbar()->isButtonEnabled(MessageEditorToolbarButton::Link));

            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            UISE_TEST_CHECK(editor.toolbar()->isButtonEnabled(MessageEditorToolbarButton::Link));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestRemoveLinkButtonVisibilityTracksCaret)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setExpandButtonVisible(true);
            // syncToolbarState() early-returns while the toolbar is hidden (see its own doc
            // comment), so RemoveLink's visibility is only ever pushed while expanded.
            editor.setExpanded(true);

            editor.insertLink(QStringLiteral("https://example.com"),QStringLiteral("Example"));

            // insertLink() deliberately leaves the caret OUTSIDE the link it just inserted (so
            // typing continues in plain text), so RemoveLink is hidden at that moment -- moving
            // the caret back INTO the link is what reveals it.
            UISE_TEST_CHECK(!editor.toolbar()->isButtonVisible(MessageEditorToolbarButton::RemoveLink));

            auto inside=editor.textEdit()->textCursor();
            inside.setPosition(3);
            editor.textEdit()->setTextCursor(inside);
            UISE_TEST_CHECK(editor.toolbar()->isButtonVisible(MessageEditorToolbarButton::RemoveLink));

            auto outside=editor.textEdit()->textCursor();
            outside.movePosition(QTextCursor::End);
            outside.insertText(QStringLiteral(" plain"));
            editor.textEdit()->setTextCursor(outside);
            UISE_TEST_CHECK(!editor.toolbar()->isButtonVisible(MessageEditorToolbarButton::RemoveLink));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestInsertLinkWysiwygRoundTrip)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.insertLink(QStringLiteral("https://example.com"),QStringLiteral("Example"));

            // Measured: a real QTextCharFormat anchor (not literal text) exports via
            // toMarkdown() as "[title](url)" bit-identical, with no baked colour of its own --
            // that is the viewer's job, never this editor's.
            UISE_TEST_CHECK_EQUAL_QSTR(
                editor.text(TextFormat::Markdown).trimmed(),
                QStringLiteral("[Example](https://example.com)")
            );

            // The anchor is a real char format on the document, and carries NO baked colour of
            // its own (Qt's own markdown importer bakes #0000ff; this editor must not).
            bool foundAnchor=false;
            for (auto block=editor.textEdit()->document()->begin(); block.isValid(); block=block.next())
            {
                for (auto it=block.begin(); !it.atEnd(); ++it)
                {
                    const auto format=it.fragment().charFormat();
                    if (format.isAnchor()
                        && format.anchorHref()==QStringLiteral("https://example.com"))
                    {
                        foundAnchor=true;
                        UISE_TEST_CHECK(!format.hasProperty(QTextFormat::ForegroundBrush));
                    }
                }
            }
            UISE_TEST_CHECK(foundAnchor);

            // The caret is deliberately left OUTSIDE the link, so the next thing typed is not
            // swallowed into it -- measured, without this "Example" + " plain" exported as
            // "[Example plain](url)".
            UISE_TEST_CHECK(!editor.textEdit()->currentCharFormat().isAnchor());

            auto typing=editor.textEdit()->textCursor();
            typing.insertText(QStringLiteral(" plain"));
            editor.textEdit()->setTextCursor(typing);
            UISE_TEST_CHECK_EQUAL_QSTR(
                editor.text(TextFormat::Markdown).trimmed(),
                QStringLiteral("[Example](https://example.com) plain")
            );
        }
    );
}

BOOST_AUTO_TEST_CASE(TestInsertLinkEmptyTitleUsesUrl)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.insertLink(QStringLiteral("https://example.com"),QString{});

            UISE_TEST_CHECK_EQUAL_QSTR(
                editor.text(TextFormat::Markdown).trimmed(),
                QStringLiteral("[https://example.com](https://example.com)")
            );
        }
    );
}

BOOST_AUTO_TEST_CASE(TestInsertLinkAddsMissingScheme)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            const auto exported=[](const QString& url, const QString& title, MessageEditingMode mode)
            {
                MessageEditor editor;
                editor.setMessageEditingMode(mode);
                editor.insertLink(url,title);
                return editor.text(TextFormat::Markdown).trimmed();
            };

            for (auto mode : {MessageEditingMode::Wysiwyg,MessageEditingMode::Markdown})
            {
                UISE_TEST_CHECK_EQUAL_QSTR(
                    exported(QStringLiteral("example.com"),QStringLiteral("Example"),mode),
                    QStringLiteral("[Example](https://example.com)")
                );
            }

            // No title: the visible text stays as typed.
            UISE_TEST_CHECK_EQUAL_QSTR(
                exported(QStringLiteral("example.com"),QString{},MessageEditingMode::Markdown),
                QStringLiteral("[example.com](https://example.com)")
            );

            const std::vector<std::pair<QString,QString>> hrefs{
                {QStringLiteral("www.example.com/a?b=c"),QStringLiteral("https://www.example.com/a?b=c")},
                {QStringLiteral("//example.com"),QStringLiteral("https://example.com")},
                {QStringLiteral("localhost:8080/x"),QStringLiteral("https://localhost:8080/x")},
                {QStringLiteral("user@example.com"),QStringLiteral("mailto:user@example.com")},
                {QStringLiteral("http://example.com"),QStringLiteral("http://example.com")},
                {QStringLiteral("mailto:a@example.com"),QStringLiteral("mailto:a@example.com")},
                {QStringLiteral("tel:+123"),QStringLiteral("tel:+123")},
                {QStringLiteral("tel:123"),QStringLiteral("tel:123")},
                {QStringLiteral("mailto:1@example.com"),QStringLiteral("mailto:1@example.com")}
            };
            for (const auto& item : hrefs)
            {
                UISE_TEST_CHECK_EQUAL_QSTR(
                    exported(item.first,QStringLiteral("T"),MessageEditingMode::Markdown),
                    QStringLiteral("[T](")+item.second+QLatin1Char(')')
                );
            }
        }
    );
}

BOOST_AUTO_TEST_CASE(TestInsertLinkMarkdownModeIsLiteralText)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Markdown);

            editor.insertLink(QStringLiteral("https://example.com"),QStringLiteral("Example"));

            // Markdown mode's document IS source text -- a literal insert, not an anchor char
            // format, and text(Markdown) must return it byte-for-byte with no escaping.
            UISE_TEST_CHECK_EQUAL_QSTR(
                editor.text(TextFormat::Markdown),
                QStringLiteral("[Example](https://example.com)")
            );
        }
    );
}

BOOST_AUTO_TEST_CASE(TestRemoveLinkClearsWholeRun)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            auto* textEdit=editor.textEdit();

            // Two same-href fragments with different weight -- the shape an anchor applied over
            // an already-formatted selection splits into (measured), and the case
            // selectLinkRunAtCursor()/removeLink() must walk across as ONE link.
            auto cursor=textEdit->textCursor();
            QTextCharFormat boldAnchor;
            boldAnchor.setAnchor(true);
            boldAnchor.setAnchorHref(QStringLiteral("https://example.com"));
            boldAnchor.setFontWeight(QFont::Bold);
            cursor.insertText(QStringLiteral("bo"),boldAnchor);

            QTextCharFormat plainAnchor;
            plainAnchor.setAnchor(true);
            plainAnchor.setAnchorHref(QStringLiteral("https://example.com"));
            cursor.insertText(QStringLiteral("ld"),plainAnchor);
            textEdit->setTextCursor(cursor);

            // Caret in the middle of the run, no selection -- removeLink() must extend to the
            // whole run itself.
            auto caret=textEdit->textCursor();
            caret.setPosition(2);
            textEdit->setTextCursor(caret);

            emit editor.toolbar()->removeLinkRequested();

            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Plain),QStringLiteral("bold"));

            bool anyAnchor=false;
            bool firstFragmentStillBold=false;
            for (auto block=textEdit->document()->begin(); block.isValid(); block=block.next())
            {
                for (auto it=block.begin(); !it.atEnd(); ++it)
                {
                    const auto fragment=it.fragment();
                    const auto format=fragment.charFormat();
                    if (format.isAnchor())
                    {
                        anyAnchor=true;
                    }
                    if (fragment.text()==QStringLiteral("bo") && format.fontWeight()>=QFont::Bold)
                    {
                        firstFragmentStillBold=true;
                    }
                }
            }

            UISE_TEST_CHECK(!anyAnchor);
            UISE_TEST_CHECK(firstFragmentStillBold);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestLinkDisabledInsideCodeFence)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);

            emit editor.toolbar()->codeBlockRequested();
            // The placeholder is left selected -- type over it to land the caret on real fenced
            // content, the same as a user would.
            auto cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("code"));
            editor.textEdit()->setTextCursor(cursor);

            QSignalSpy spy(&editor,&AbstractMessageEditor::linkRequested);
            emit editor.toolbar()->linkRequested();
            UISE_TEST_CHECK_EQUAL(spy.count(),0);

            editor.insertLink(QStringLiteral("https://example.com"),QStringLiteral("Example"));
            UISE_TEST_CHECK(!editor.text(TextFormat::Markdown).contains(QStringLiteral("[Example]")));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestContextMenuRemoveLinkOnlyWhenInsideLink)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            Style::instance().applyStyleSheet();

            MessageEditor editor;
            editor.insertLink(QStringLiteral("https://example.com"),QStringLiteral("Example"));

            auto findFormatting=[](const std::vector<MenuItem>& items) -> const std::vector<MenuItem>*
            {
                for (const auto& item : items)
                {
                    if (item.id==static_cast<int>(MessageEditorMenuAction::Formatting))
                    {
                        return &item.children;
                    }
                }
                return nullptr;
            };
            auto hasRow=[](const std::vector<MenuItem>& items, MessageEditorMenuAction action)
            {
                for (const auto& item : items)
                {
                    if (item.id==static_cast<int>(action))
                    {
                        return true;
                    }
                }
                return false;
            };

            std::vector<MenuItem> captured;
            editor.setContextMenuHandler([&](std::vector<MenuItem>& items) { captured=items; });

            // Caret moved INTO the link -- insertLink() itself leaves it just outside, so the
            // next thing typed is not swallowed into the link.
            auto inside=editor.textEdit()->textCursor();
            inside.setPosition(3);
            editor.textEdit()->setTextCursor(inside);

            QMetaObject::invokeMethod(&editor,"showContextMenu",Q_ARG(QPoint,QPoint(0,0)));
            auto* formatting=findFormatting(captured);
            UISE_TEST_REQUIRE(formatting!=nullptr);
            UISE_TEST_CHECK(hasRow(*formatting,MessageEditorMenuAction::Link));
            UISE_TEST_CHECK(hasRow(*formatting,MessageEditorMenuAction::RemoveLink));

            captured.clear();
            auto cursor=editor.textEdit()->textCursor();
            cursor.movePosition(QTextCursor::End);
            cursor.insertText(QStringLiteral(" plain"));
            editor.textEdit()->setTextCursor(cursor);

            QMetaObject::invokeMethod(&editor,"showContextMenu",Q_ARG(QPoint,QPoint(0,0)));
            formatting=findFormatting(captured);
            UISE_TEST_REQUIRE(formatting!=nullptr);
            UISE_TEST_CHECK(hasRow(*formatting,MessageEditorMenuAction::Link));
            UISE_TEST_CHECK(!hasRow(*formatting,MessageEditorMenuAction::RemoveLink));
        }
    );
}

namespace {

//! Send a single key press directly to the editor's text edit -- same idiom as pressTab() above,
//! generalized to any key/modifier/text payload (Stage 6's Backspace/Delete/typing/Escape tests
//! all need this, and none of the existing helpers cover it).
void pressKey(MessageEditor& editor, int key, Qt::KeyboardModifiers modifiers=Qt::NoModifier,
              const QString& text={})
{
    QKeyEvent event(QEvent::KeyPress,key,modifiers,text);
    QApplication::sendEvent(editor.textEdit(),&event);
}

//! Insert a mention run directly via char format, bypassing MessageEditor::insertMention() --
//! used by the atomicity-guard tests below, which exercise EnhancedTextEdit's keyPressEvent()
//! independent of the insert API that normally builds this shape.
void insertRawMention(QTextCursor& cursor, const QString& uid, const QString& title)
{
    QTextCharFormat format;
    format.setAnchor(true);
    format.setAnchorHref(mentionHref(uid));
    cursor.insertText(title,format);
}

//! Whether the document holds any fragment anchored on `href` -- the after-the-fact check every
//! "whole run removed cleanly, no residue" test below converges on.
bool documentHasAnchor(QTextDocument* document, const QString& href)
{
    for (auto block=document->begin(); block.isValid(); block=block.next())
    {
        for (auto it=block.begin(); !it.atEnd(); ++it)
        {
            const auto format=it.fragment().charFormat();
            if (format.isAnchor() && format.anchorHref()==href)
            {
                return true;
            }
        }
    }
    return false;
}

}

BOOST_AUTO_TEST_CASE(TestMentionButtonHiddenUntilHostOptsIn)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            UISE_TEST_CHECK(!editor.isMentionButtonVisible());
            UISE_TEST_CHECK(!editor.toolbar()->isButtonVisible(MessageEditorToolbarButton::Mention));

            editor.setMentionButtonVisible(true);
            UISE_TEST_CHECK(editor.isMentionButtonVisible());
            UISE_TEST_CHECK(editor.toolbar()->isButtonVisible(MessageEditorToolbarButton::Mention));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestMentionMenuRowHiddenUntilHostOptsIn)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            Style::instance().applyStyleSheet();

            MessageEditor editor;
            UISE_TEST_CHECK(!editor.isMentionMenuItemVisible());

            std::vector<MenuItem> captured;
            editor.setContextMenuHandler([&](std::vector<MenuItem>& items) { captured=items; });

            auto hasMention=[](const std::vector<MenuItem>& items)
            {
                for (const auto& item : items)
                {
                    if (item.id==static_cast<int>(MessageEditorMenuAction::Mention))
                    {
                        return true;
                    }
                }
                return false;
            };

            QMetaObject::invokeMethod(&editor,"showContextMenu",Q_ARG(QPoint,QPoint(0,0)));
            UISE_TEST_CHECK(!hasMention(captured));

            captured.clear();
            editor.setMentionMenuItemVisible(true);
            QMetaObject::invokeMethod(&editor,"showContextMenu",Q_ARG(QPoint,QPoint(0,0)));
            UISE_TEST_CHECK(hasMention(captured));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestMentionButtonEnabledInEveryMode)
{
    // Deviation from Link's own gating (Stage 6, confirmed decision): Mention's plain
    // "@username" form is valid in Plaintext too, so unlike Link the button stays enabled there
    // -- see FormattingButtons' own comment in messageeditortoolbar.cpp.
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Plaintext);
            UISE_TEST_CHECK(editor.toolbar()->isButtonEnabled(MessageEditorToolbarButton::Mention));

            editor.setMessageEditingMode(MessageEditingMode::Markdown);
            UISE_TEST_CHECK(editor.toolbar()->isButtonEnabled(MessageEditorToolbarButton::Mention));

            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            UISE_TEST_CHECK(editor.toolbar()->isButtonEnabled(MessageEditorToolbarButton::Mention));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestInsertMentionWysiwygRoundTrip)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.insertMention(QStringLiteral("usr1"),QStringLiteral("Alice"));

            // Measured: round-trips through toMarkdown() as "[title](whitem-mention:uid)"
            // byte-identically, same shape as insertLink().
            UISE_TEST_CHECK_EQUAL_QSTR(
                editor.text(TextFormat::Markdown).trimmed(),
                QStringLiteral("[Alice](whitem-mention:usr1)")
            );

            bool foundAnchor=false;
            for (auto block=editor.textEdit()->document()->begin(); block.isValid(); block=block.next())
            {
                for (auto it=block.begin(); !it.atEnd(); ++it)
                {
                    const auto format=it.fragment().charFormat();
                    if (format.isAnchor() && format.anchorHref()==QStringLiteral("whitem-mention:usr1"))
                    {
                        foundAnchor=true;
                        UISE_TEST_CHECK(!format.hasProperty(QTextFormat::ForegroundBrush));
                    }
                }
            }
            UISE_TEST_CHECK(foundAnchor);

            // Same continuation fix insertLink() established -- the caret is left OUTSIDE the
            // mention, so the next thing typed is not swallowed into it.
            UISE_TEST_CHECK(!editor.textEdit()->currentCharFormat().isAnchor());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestInsertMentionMarkdownModeIsLiteralText)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Markdown);
            editor.insertMention(QStringLiteral("usr1"),QStringLiteral("Alice"));

            // Markdown mode's document IS source text -- a literal insert, byte-for-byte.
            UISE_TEST_CHECK_EQUAL_QSTR(
                editor.text(TextFormat::Markdown),
                QStringLiteral("[Alice](whitem-mention:usr1)")
            );
        }
    );
}

BOOST_AUTO_TEST_CASE(TestInsertMentionRefusedInPlaintextMode)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Plaintext);
            editor.insertMention(QStringLiteral("usr1"),QStringLiteral("Alice"));

            // There is no way to carry a hidden uid in a document with no markup -- refused
            // entirely, unlike insertMentionText() which is the Plaintext route.
            UISE_TEST_CHECK(editor.isEmpty());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestInsertMentionRefusedInsideCodeFenceAndInsideALink)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;

            emit editor.toolbar()->codeBlockRequested();
            auto cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("code"));
            editor.textEdit()->setTextCursor(cursor);

            editor.insertMention(QStringLiteral("usr1"),QStringLiteral("Alice"));
            UISE_TEST_CHECK(!editor.text(TextFormat::Markdown).contains(QStringLiteral("whitem-mention")));

            MessageEditor linkEditor;
            linkEditor.insertLink(QStringLiteral("https://example.com"),QStringLiteral("Example"));
            auto inside=linkEditor.textEdit()->textCursor();
            inside.setPosition(3);
            linkEditor.textEdit()->setTextCursor(inside);

            linkEditor.insertMention(QStringLiteral("usr1"),QStringLiteral("Alice"));
            // Refused: a mention anchor inserted mid-link would split the link's own run without
            // producing anything sensible either. The link itself must survive untouched.
            UISE_TEST_CHECK(!linkEditor.text(TextFormat::Markdown).contains(QStringLiteral("whitem-mention")));
            UISE_TEST_CHECK(linkEditor.text(TextFormat::Markdown).contains(QStringLiteral("[Example](https://example.com)")));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestInsertMentionTextWorksInEveryMode)
{
    // The confirmed Stage 6 decision -- unlike insertLink()/insertMention(), valid in EVERY
    // mode, Plaintext included, because the payload is ordinary text with no markup meaning.
    for (auto mode : {MessageEditingMode::Wysiwyg,MessageEditingMode::Markdown,MessageEditingMode::Plaintext})
    {
        TestThread::instance()->execGuiThread(
            [&]()
            {
                MessageEditor editor;
                editor.setMessageEditingMode(mode);
                editor.insertMentionText(QStringLiteral("alice"));

                UISE_TEST_CHECK(editor.text(TextFormat::Plain).contains(QStringLiteral("@alice")));
                // Never an anchor -- a plain mention carries no href in any mode.
                UISE_TEST_CHECK(!editor.text(TextFormat::Html).contains(QStringLiteral("<a ")));
            }
        );
    }
}

BOOST_AUTO_TEST_CASE(TestInsertMentionReplacesTypedAtWord)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            auto cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("hi @ali"));
            editor.textEdit()->setTextCursor(cursor);

            editor.insertMention(QStringLiteral("usr1"),QStringLiteral("Alice Anderson"));

            // The typed "@ali" is REPLACED, '@' included -- not left beside the inserted mention.
            const auto markdown=editor.text(TextFormat::Markdown).trimmed();
            UISE_TEST_CHECK_EQUAL_QSTR(markdown,QStringLiteral("hi [Alice Anderson](whitem-mention:usr1)"));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestMentionQuerySignalTracksTypedWord)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            QSignalSpy spy(&editor,&AbstractMessageEditor::mentionQueryChanged);

            auto cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("@"));
            editor.textEdit()->setTextCursor(cursor);
            UISE_TEST_REQUIRE_EQUAL(spy.count(),1);
            UISE_TEST_CHECK_EQUAL_QSTR(spy.at(0).at(0).toString(),QString{});

            cursor.insertText(QStringLiteral("a"));
            editor.textEdit()->setTextCursor(cursor);
            UISE_TEST_REQUIRE_EQUAL(spy.count(),2);
            UISE_TEST_CHECK_EQUAL_QSTR(spy.at(1).at(0).toString(),QStringLiteral("a"));

            cursor.insertText(QStringLiteral("li"));
            editor.textEdit()->setTextCursor(cursor);
            UISE_TEST_REQUIRE_EQUAL(spy.count(),3);
            UISE_TEST_CHECK_EQUAL_QSTR(spy.at(2).at(0).toString(),QStringLiteral("ali"));

            QSignalSpy closedSpy(&editor,&AbstractMessageEditor::mentionQueryClosed);
            cursor.insertText(QStringLiteral(" "));
            editor.textEdit()->setTextCursor(cursor);
            UISE_TEST_CHECK_EQUAL(closedSpy.count(),1);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestMentionQueryNeedsWordStartAt)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            QSignalSpy spy(&editor,&AbstractMessageEditor::mentionQueryChanged);

            // '@' in the MIDDLE of a token (an e-mail address, say) is not a mention gesture.
            auto cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("a@b"));
            editor.textEdit()->setTextCursor(cursor);
            UISE_TEST_CHECK_EQUAL(spy.count(),0);

            // Preceded by whitespace -- a genuine candidate.
            cursor.insertText(QStringLiteral(" @c"));
            editor.textEdit()->setTextCursor(cursor);
            UISE_TEST_REQUIRE_EQUAL(spy.count(),1);
            UISE_TEST_CHECK_EQUAL_QSTR(spy.at(0).at(0).toString(),QStringLiteral("c"));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestMentionQuerySuppressedInFenceLinkAndTable)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            emit editor.toolbar()->codeBlockRequested();
            QSignalSpy fenceSpy(&editor,&AbstractMessageEditor::mentionQueryChanged);
            auto cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral(" @x"));
            editor.textEdit()->setTextCursor(cursor);
            UISE_TEST_CHECK_EQUAL(fenceSpy.count(),0);
        }
    );

    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.insertLink(QStringLiteral("https://example.com"),QStringLiteral("Example"));
            auto inside=editor.textEdit()->textCursor();
            inside.setPosition(3);
            editor.textEdit()->setTextCursor(inside);

            QSignalSpy linkSpy(&editor,&AbstractMessageEditor::mentionQueryChanged);
            // Inherits the anchor's own char format, same as real typing inside a link would --
            // cursor.charFormat().isAnchor() gates detection regardless of href.
            auto cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("@"));
            editor.textEdit()->setTextCursor(cursor);
            UISE_TEST_CHECK_EQUAL(linkSpy.count(),0);
        }
    );

    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            auto cursor=editor.textEdit()->textCursor();
            cursor.insertTable(2,2);
            editor.textEdit()->setTextCursor(cursor);

            QSignalSpy tableSpy(&editor,&AbstractMessageEditor::mentionQueryChanged);
            auto inCell=editor.textEdit()->textCursor();
            inCell.insertText(QStringLiteral(" @y"));
            editor.textEdit()->setTextCursor(inCell);
            UISE_TEST_CHECK_EQUAL(tableSpy.count(),0);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestMentionQueryClosedOnEscapeAndNotReopenedByTypingOn)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            auto cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("@ali"));
            editor.textEdit()->setTextCursor(cursor);
            UISE_TEST_CHECK(editor.textEdit()->mentionQueryAtCursor().isActive);

            QSignalSpy closedSpy(&editor,&AbstractMessageEditor::mentionQueryClosed);
            QSignalSpy changedSpy(&editor,&AbstractMessageEditor::mentionQueryChanged);
            pressKey(editor,Qt::Key_Escape);
            UISE_TEST_CHECK_EQUAL(closedSpy.count(),1);

            // Typing ON in the SAME word must not reopen it -- the dismissal latch lives in
            // updateMentionQuery(), not in mentionQueryAtCursor() itself (which stays a pure,
            // stateless query), so the effect is asserted via the signal rather than the query.
            auto more=editor.textEdit()->textCursor();
            more.insertText(QStringLiteral("ce"));
            editor.textEdit()->setTextCursor(more);
            UISE_TEST_CHECK_EQUAL(changedSpy.count(),0);

            // Starting a NEW word clears the latch.
            auto next=editor.textEdit()->textCursor();
            next.insertText(QStringLiteral(" @bob"));
            editor.textEdit()->setTextCursor(next);
            UISE_TEST_CHECK_EQUAL(changedSpy.count(),1);
        }
    );
}

//--------------------------------------------------------------------------
// Hashtag query: the counterpart of the mention query for a "#word" (hashtagQueryChanged() and the others), off by default.
//--------------------------------------------------------------------------

BOOST_AUTO_TEST_CASE(TestHashtagQueryIsOffUntilHostOptsIn)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            QSignalSpy spy(&editor,&AbstractMessageEditor::hashtagQueryChanged);

            auto cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("#tr"));
            editor.textEdit()->setTextCursor(cursor);
            UISE_TEST_CHECK(!editor.textEdit()->hashtagQueryAtCursor().isActive);
            UISE_TEST_CHECK_EQUAL(spy.count(),0);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestHashtagQuerySignalTracksTypedWord)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.textEdit()->setHashtagDetectionEnabled(true);
            QSignalSpy spy(&editor,&AbstractMessageEditor::hashtagQueryChanged);
            QSignalSpy mentionSpy(&editor,&AbstractMessageEditor::mentionQueryChanged);

            auto cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("#"));
            editor.textEdit()->setTextCursor(cursor);
            UISE_TEST_REQUIRE_EQUAL(spy.count(),1);
            UISE_TEST_CHECK_EQUAL_QSTR(spy.at(0).at(0).toString(),QString{});
            UISE_TEST_CHECK_EQUAL(spy.at(0).at(1).toInt(),0);

            cursor.insertText(QStringLiteral("tr"));
            editor.textEdit()->setTextCursor(cursor);
            UISE_TEST_REQUIRE(spy.count()>=2);
            UISE_TEST_CHECK_EQUAL_QSTR(spy.last().at(0).toString(),QStringLiteral("tr"));

            // letters of any script and the underscore belong to the word
            cursor.insertText(QStringLiteral("_мир"));
            editor.textEdit()->setTextCursor(cursor);
            UISE_TEST_CHECK_EQUAL_QSTR(spy.last().at(0).toString(),QStringLiteral("tr_мир"));

            // a '#' word is no '@' word
            UISE_TEST_CHECK_EQUAL(mentionSpy.count(),0);

            QSignalSpy closedSpy(&editor,&AbstractMessageEditor::hashtagQueryClosed);
            cursor.insertText(QStringLiteral(" "));
            editor.textEdit()->setTextCursor(cursor);
            UISE_TEST_CHECK_EQUAL(closedSpy.count(),1);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestHashtagQueryNeedsAHashThatIsNotGlued)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.textEdit()->setHashtagDetectionEnabled(true);
            QSignalSpy spy(&editor,&AbstractMessageEditor::hashtagQueryChanged);

            // glued to a letter or a digit before it: "abc#d", "C#x", "5#6"
            auto cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("abc#d C#x 5#6"));
            editor.textEdit()->setTextCursor(cursor);
            UISE_TEST_CHECK_EQUAL(spy.count(),0);
            UISE_TEST_CHECK(!editor.textEdit()->hashtagQueryAtCursor().isActive);

            // after a bracket and after another '#': a tag
            cursor.insertText(QStringLiteral(" (#a"));
            editor.textEdit()->setTextCursor(cursor);
            UISE_TEST_CHECK(editor.textEdit()->hashtagQueryAtCursor().isActive);
            cursor.insertText(QStringLiteral(" ##b"));
            editor.textEdit()->setTextCursor(cursor);
            const auto query=editor.textEdit()->hashtagQueryAtCursor();
            UISE_TEST_CHECK(query.isActive);
            UISE_TEST_CHECK_EQUAL_QSTR(query.prefix,QStringLiteral("b"));

            // a heading marker is not a tag: the '#' is followed by a space
            MessageEditor other;
            other.textEdit()->setHashtagDetectionEnabled(true);
            auto otherCursor=other.textEdit()->textCursor();
            otherCursor.insertText(QStringLiteral("# Title"));
            other.textEdit()->setTextCursor(otherCursor);
            UISE_TEST_CHECK(!other.textEdit()->hashtagQueryAtCursor().isActive);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestHashtagQuerySuppressedInFenceLinkAndSelection)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.textEdit()->setHashtagDetectionEnabled(true);
            emit editor.toolbar()->codeBlockRequested();
            QSignalSpy fenceSpy(&editor,&AbstractMessageEditor::hashtagQueryChanged);
            auto cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral(" #x"));
            editor.textEdit()->setTextCursor(cursor);
            UISE_TEST_CHECK_EQUAL(fenceSpy.count(),0);
        }
    );

    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.textEdit()->setHashtagDetectionEnabled(true);
            editor.insertLink(QStringLiteral("https://example.com"),QStringLiteral("Example"));
            auto inside=editor.textEdit()->textCursor();
            inside.setPosition(3);
            editor.textEdit()->setTextCursor(inside);

            QSignalSpy linkSpy(&editor,&AbstractMessageEditor::hashtagQueryChanged);
            auto cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("#"));
            editor.textEdit()->setTextCursor(cursor);
            UISE_TEST_CHECK_EQUAL(linkSpy.count(),0);
        }
    );

    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.textEdit()->setHashtagDetectionEnabled(true);
            auto cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("#tag"));
            editor.textEdit()->setTextCursor(cursor);
            UISE_TEST_CHECK(editor.textEdit()->hashtagQueryAtCursor().isActive);

            // a selection means the user is not mid-typing a word
            editor.textEdit()->selectAll();
            UISE_TEST_CHECK(!editor.textEdit()->hashtagQueryAtCursor().isActive);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestHashtagQueryClosedOnEscapeAndNotReopenedByTypingOn)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.textEdit()->setHashtagDetectionEnabled(true);
            auto cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("#tr"));
            editor.textEdit()->setTextCursor(cursor);
            UISE_TEST_REQUIRE(editor.textEdit()->hashtagQueryAtCursor().isActive);

            QSignalSpy closedSpy(&editor,&AbstractMessageEditor::hashtagQueryClosed);
            QSignalSpy changedSpy(&editor,&AbstractMessageEditor::hashtagQueryChanged);
            pressKey(editor,Qt::Key_Escape);
            UISE_TEST_CHECK_EQUAL(closedSpy.count(),1);

            // typing on in the same word does not reopen it
            auto more=editor.textEdit()->textCursor();
            more.insertText(QStringLiteral("av"));
            editor.textEdit()->setTextCursor(more);
            UISE_TEST_CHECK_EQUAL(changedSpy.count(),0);

            // a new word does
            auto next=editor.textEdit()->textCursor();
            next.insertText(QStringLiteral(" #b"));
            editor.textEdit()->setTextCursor(next);
            UISE_TEST_CHECK_EQUAL(changedSpy.count(),1);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestInsertHashtagTextWorksInEveryModeAndReplacesTheWord)
{
    for (auto mode : {MessageEditingMode::Wysiwyg,MessageEditingMode::Markdown,MessageEditingMode::Plaintext})
    {
        TestThread::instance()->execGuiThread(
            [&]()
            {
                MessageEditor editor;
                editor.setMessageEditingMode(mode);
                editor.textEdit()->setHashtagDetectionEnabled(true);
                auto cursor=editor.textEdit()->textCursor();
                cursor.insertText(QStringLiteral("see #tra"));
                editor.textEdit()->setTextCursor(cursor);

                editor.insertHashtagText(QStringLiteral("#travel"));

                // the typed word is REPLACED (one '#', not two), followed by a space at the end of the line; never an anchor
                const auto text=editor.text(TextFormat::Plain);
                UISE_TEST_CHECK(text.startsWith(QStringLiteral("see #travel")));
                UISE_TEST_CHECK_EQUAL(text.count(QLatin1Char('#')),1);
                UISE_TEST_CHECK(!text.contains(QStringLiteral("#tra#")));
                UISE_TEST_CHECK(!editor.text(TextFormat::Html).contains(QStringLiteral("<a ")));
            }
        );
    }
}

BOOST_AUTO_TEST_CASE(TestInsertHashtagTextReplacesTheWholeWordInTheMiddle)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.textEdit()->setHashtagDetectionEnabled(true);
            auto cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("#trxyz and more"));
            cursor.setPosition(3);
            editor.textEdit()->setTextCursor(cursor);
            UISE_TEST_REQUIRE(editor.textEdit()->hashtagQueryAtCursor().isActive);

            // the caret is inside the word: what follows it in the word goes too, and no space is added in a sentence
            editor.insertHashtagText(QStringLiteral("travel"));
            const auto text=editor.text(TextFormat::Plain);
            UISE_TEST_CHECK(text.startsWith(QStringLiteral("#travel and more")));
            UISE_TEST_CHECK_EQUAL(text.count(QLatin1Char('#')),1);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestBackspaceRemovesWholeMention)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            auto* textEdit=editor.textEdit();
            auto cursor=textEdit->textCursor();
            cursor.insertText(QStringLiteral("hi "));
            insertRawMention(cursor,QStringLiteral("usr1"),QStringLiteral("Alice"));
            cursor.insertText(QStringLiteral(" there"),QTextCharFormat{});
            const auto runEnd=3+5; // "hi " + "Alice"

            auto atEnd=textEdit->textCursor();
            atEnd.setPosition(runEnd);
            textEdit->setTextCursor(atEnd);

            pressKey(editor,Qt::Key_Backspace);

            UISE_TEST_CHECK(!documentHasAnchor(textEdit->document(),mentionHref(QStringLiteral("usr1"))));
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Plain).trimmed(),QStringLiteral("hi  there"));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestBackspaceAtMentionLeadingEdgeIsNotDestructive)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            auto* textEdit=editor.textEdit();
            auto cursor=textEdit->textCursor();
            // The mention starts the DOCUMENT -- the measured edge case where charFormat() at
            // position 0 falls back to the FOLLOWING character.
            insertRawMention(cursor,QStringLiteral("usr1"),QStringLiteral("Alice"));

            auto atStart=textEdit->textCursor();
            atStart.setPosition(0);
            textEdit->setTextCursor(atStart);

            pressKey(editor,Qt::Key_Backspace);

            // An ordinary no-op Backspace at document start -- the mention must survive intact.
            UISE_TEST_CHECK(documentHasAnchor(textEdit->document(),mentionHref(QStringLiteral("usr1"))));
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Plain).trimmed(),QStringLiteral("Alice"));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestDeleteRemovesWholeMention)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            auto* textEdit=editor.textEdit();
            auto cursor=textEdit->textCursor();
            cursor.insertText(QStringLiteral("hi "));
            insertRawMention(cursor,QStringLiteral("usr1"),QStringLiteral("Alice"));
            cursor.insertText(QStringLiteral(" there"),QTextCharFormat{});

            auto atStart=textEdit->textCursor();
            atStart.setPosition(3); // start of the mention run
            textEdit->setTextCursor(atStart);

            pressKey(editor,Qt::Key_Delete);

            UISE_TEST_CHECK(!documentHasAnchor(textEdit->document(),mentionHref(QStringLiteral("usr1"))));
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Plain).trimmed(),QStringLiteral("hi  there"));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestTypingInsideMentionLandsAfterIt)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            auto* textEdit=editor.textEdit();
            auto cursor=textEdit->textCursor();
            cursor.insertText(QStringLiteral("hi "));
            insertRawMention(cursor,QStringLiteral("usr1"),QStringLiteral("Alice"));

            // Strictly INSIDE the run (between 'l' and 'i' of "Alice").
            auto middle=textEdit->textCursor();
            middle.setPosition(5);
            textEdit->setTextCursor(middle);

            pressKey(editor,Qt::Key_X,Qt::NoModifier,QStringLiteral("X"));

            // The mention's TITLE is untouched -- "X" landed after it, not inside it.
            UISE_TEST_CHECK(documentHasAnchor(textEdit->document(),mentionHref(QStringLiteral("usr1"))));
            UISE_TEST_CHECK_EQUAL_QSTR(
                editor.text(TextFormat::Markdown).trimmed(),
                QStringLiteral("hi [Alice](whitem-mention:usr1)X")
            );
        }
    );
}

BOOST_AUTO_TEST_CASE(TestTypingAtMentionEndIsNotSwallowed)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            auto* textEdit=editor.textEdit();
            auto cursor=textEdit->textCursor();
            cursor.insertText(QStringLiteral("hi "));
            insertRawMention(cursor,QStringLiteral("usr1"),QStringLiteral("Alice"));

            // Exactly at the run's END, the same boundary insertLink()'s own continuation fix
            // covers at the instant of insertion -- this proves the guard re-applies it for a
            // caret the user later navigated back to.
            auto atEnd=textEdit->textCursor();
            atEnd.setPosition(8); // "hi " (3) + "Alice" (5)
            textEdit->setTextCursor(atEnd);

            pressKey(editor,Qt::Key_X,Qt::NoModifier,QStringLiteral("X"));

            UISE_TEST_CHECK_EQUAL_QSTR(
                editor.text(TextFormat::Markdown).trimmed(),
                QStringLiteral("hi [Alice](whitem-mention:usr1)X")
            );
        }
    );
}

BOOST_AUTO_TEST_CASE(TestReturnAfterMentionStartsCleanBlock)
{
    // Regression test: measured that a real Return keypress right after a mention did NOT split
    // the block at all -- the anchor format survived onto the new line and the mention's own
    // fragment gained an embedded '\r', exporting as "[Alice\n](whitem-mention:usr1)X" instead of
    // two clean lines. A bare QTextCursor::insertBlock() call alone does not reproduce this in
    // isolation -- the defect lives specifically in QWidgetTextControl's own Return handling.
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setFinishOnEnter(false); // Enter inserts a newline here, it doesn't "send"
            auto* textEdit=editor.textEdit();
            auto cursor=textEdit->textCursor();
            insertRawMention(cursor,QStringLiteral("usr1"),QStringLiteral("Alice"));

            pressKey(editor,Qt::Key_Return,Qt::NoModifier,QStringLiteral("\r"));
            pressKey(editor,Qt::Key_X,Qt::NoModifier,QStringLiteral("X"));

            // Two REAL blocks in the live document -- the fix's own mechanism (insertBlock() done
            // by hand, key consumed) actually ran, rather than Qt's own (buggy) Return handling.
            UISE_TEST_CHECK_EQUAL(textEdit->document()->blockCount(),2);
            UISE_TEST_CHECK(documentHasAnchor(textEdit->document(),mentionHref(QStringLiteral("usr1"))));

            // 'X' itself must not be an anchor -- the whole point of clearing the continuation
            // format before inserting the block.
            for (auto it=textEdit->document()->lastBlock().begin(); !it.atEnd(); ++it)
            {
                UISE_TEST_CHECK(!it.fragment().charFormat().isAnchor());
            }

            // mergeProseBlocksForExport() joins two adjacent ORDINARY paragraphs with a single
            // newline on export (task-message-formatting-plan.md §4c.10's own "one Return, one
            // newline" rule) -- so the two live blocks above still export as ONE markdown
            // newline, not a blank line, and NOT with the '\r' folded into the link's own title.
            UISE_TEST_CHECK_EQUAL_QSTR(
                editor.text(TextFormat::Markdown).trimmed(),
                QStringLiteral("[Alice](whitem-mention:usr1)\nX")
            );
        }
    );
}

BOOST_AUTO_TEST_CASE(TestReturnInsideMentionKeepsItWholeOnFirstLine)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setFinishOnEnter(false);
            auto* textEdit=editor.textEdit();
            auto cursor=textEdit->textCursor();
            insertRawMention(cursor,QStringLiteral("usr1"),QStringLiteral("Alice"));

            // Strictly INSIDE the run (between 'l' and 'i').
            auto middle=textEdit->textCursor();
            middle.setPosition(2);
            textEdit->setTextCursor(middle);

            pressKey(editor,Qt::Key_Return,Qt::NoModifier,QStringLiteral("\r"));

            // The mention is not split by Return landing mid-title -- the whole title stays on
            // the FIRST block, and the caret's new block starts empty right after it, consistent
            // with the same rule the Backspace/Delete/typing branches already follow.
            UISE_TEST_CHECK_EQUAL(textEdit->document()->blockCount(),2);
            UISE_TEST_CHECK_EQUAL_QSTR(textEdit->document()->firstBlock().text(),QStringLiteral("Alice"));
            UISE_TEST_CHECK(textEdit->document()->lastBlock().text().isEmpty());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestReturnAfterMentionWithNothingTypedExportsCleanly)
{
    // Regression for the ACTUAL root cause (found on real testing, not where it was first
    // suspected): the atomicity guard's own Return handling already produced two clean live
    // blocks -- this reproduces the exact reported shape (a mention, Enter, nothing typed after)
    // to pin mergeProseBlocksForExport()'s OWN bug, which is what actually corrupted the export.
    // That function joined two blocks for export by inserting a U+2028 separator with NO explicit
    // format, inheriting whatever format sat at the boundary; when the first block ended on an
    // anchor, the separator merged into the anchor's own fragment and qtextmarkdownwriter
    // serialized it as a literal newline INSIDE the mention's title --
    // "[Frank Fisher\n](whitem-mention:usr-0006)" -- regardless of anything typed afterward.
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setFinishOnEnter(false);
            editor.insertMention(QStringLiteral("usr-0006"),QStringLiteral("Frank Fisher"));

            pressKey(editor,Qt::Key_Return,Qt::NoModifier,QStringLiteral("\r"));

            UISE_TEST_CHECK_EQUAL_QSTR(
                editor.text(TextFormat::Markdown).trimmed(),
                QStringLiteral("[Frank Fisher](whitem-mention:usr-0006)")
            );
        }
    );
}

BOOST_AUTO_TEST_CASE(TestReturnAfterOrdinaryLinkExportsCleanlyToo)
{
    // mergeProseBlocksForExport() does not special-case mentions -- it treats every ANCHOR
    // identically, so a plain Stage 5b hyperlink sitting at a block boundary was equally exposed
    // to the same latent bug (pre-existing since Stage 5b, only surfaced by Stage 6 testing).
    // Guards the general fix in that function, not just the mention-specific symptom that found it.
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setFinishOnEnter(false);
            editor.insertLink(QStringLiteral("https://example.com"),QStringLiteral("Example"));

            pressKey(editor,Qt::Key_Return,Qt::NoModifier,QStringLiteral("\r"));

            UISE_TEST_CHECK_EQUAL_QSTR(
                editor.text(TextFormat::Markdown).trimmed(),
                QStringLiteral("[Example](https://example.com)")
            );
        }
    );
}

BOOST_AUTO_TEST_CASE(TestPartialSelectionDeleteRemovesWholeMention)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            auto* textEdit=editor.textEdit();
            auto cursor=textEdit->textCursor();
            cursor.insertText(QStringLiteral("hi "));
            const auto mentionStart=cursor.position();
            insertRawMention(cursor,QStringLiteral("usr1"),QStringLiteral("Alice"));
            cursor.insertText(QStringLiteral(" there"),QTextCharFormat{});

            // A selection starting BEFORE the run and ending STRICTLY INSIDE it -- the measured
            // worst case: deleted unguarded, this leaves a smaller anchor still carrying the
            // same href.
            auto selection=textEdit->textCursor();
            selection.setPosition(mentionStart-1);
            selection.setPosition(mentionStart+3,QTextCursor::KeepAnchor);
            textEdit->setTextCursor(selection);

            pressKey(editor,Qt::Key_Backspace);

            UISE_TEST_CHECK(!documentHasAnchor(textEdit->document(),mentionHref(QStringLiteral("usr1"))));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestCutSnapsToWholeMention)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            auto* textEdit=editor.textEdit();
            auto cursor=textEdit->textCursor();
            cursor.insertText(QStringLiteral("hi "));
            const auto mentionStart=cursor.position();
            insertRawMention(cursor,QStringLiteral("usr1"),QStringLiteral("Alice"));
            cursor.insertText(QStringLiteral(" there"),QTextCharFormat{});

            auto selection=textEdit->textCursor();
            selection.setPosition(mentionStart-1);
            selection.setPosition(mentionStart+3,QTextCursor::KeepAnchor);
            textEdit->setTextCursor(selection);

            editor.cut();

            UISE_TEST_CHECK(!documentHasAnchor(textEdit->document(),mentionHref(QStringLiteral("usr1"))));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestMentionPaintedWithItsOwnColorWithoutTouchingDocument)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            auto* textEdit=editor.textEdit();
            textEdit->setLinkColor(QColor(0x1A,0x6F,0xD4));
            textEdit->setMentionColor(QColor(0x7A,0x3F,0xBF));

            editor.insertMention(QStringLiteral("usr1"),QStringLiteral("Alice"));

            const auto formats=textEdit->document()->firstBlock().layout()->formats();
            bool paintedMentionColor=false;
            for (const auto& range : formats)
            {
                if (range.format.foreground().color()==QColor(0x7A,0x3F,0xBF))
                {
                    paintedMentionColor=true;
                }
            }
            UISE_TEST_CHECK(paintedMentionColor);

            for (auto it=textEdit->document()->firstBlock().begin(); !it.atEnd(); ++it)
            {
                UISE_TEST_CHECK(!it.fragment().charFormat().hasProperty(QTextFormat::ForegroundBrush));
            }
        }
    );
}

BOOST_AUTO_TEST_CASE(TestMentionFallsBackToLinkColorWhenUnset)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            auto* textEdit=editor.textEdit();
            textEdit->setLinkColor(QColor(0x1A,0x6F,0xD4));
            // mentionColor left INVALID -- a mention falls back to the blanket link colour, same
            // rule ChatMessageTextBrowser::applyDocumentStyle() follows for the viewer.

            editor.insertMention(QStringLiteral("usr1"),QStringLiteral("Alice"));

            const auto formats=textEdit->document()->firstBlock().layout()->formats();
            bool paintedLinkColor=false;
            for (const auto& range : formats)
            {
                if (range.format.foreground().color()==QColor(0x1A,0x6F,0xD4))
                {
                    paintedLinkColor=true;
                }
            }
            UISE_TEST_CHECK(paintedLinkColor);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestRemoveLinkLeavesAMentionAlone)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.insertMention(QStringLiteral("usr1"),QStringLiteral("Alice"));

            auto inside=editor.textEdit()->textCursor();
            inside.setPosition(3);
            editor.textEdit()->setTextCursor(inside);

            // Same signal removeLink() itself listens to -- a mention has no "remove" action of
            // its own, so this must be a no-op.
            emit editor.toolbar()->removeLinkRequested();

            UISE_TEST_CHECK(documentHasAnchor(editor.textEdit()->document(),mentionHref(QStringLiteral("usr1"))));
            UISE_TEST_CHECK_EQUAL_QSTR(
                editor.text(TextFormat::Markdown).trimmed(),
                QStringLiteral("[Alice](whitem-mention:usr1)")
            );
        }
    );
}

BOOST_AUTO_TEST_CASE(TestInsideMentionDoesNotOfferRemoveLink)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            Style::instance().applyStyleSheet();

            MessageEditor editor;
            editor.setExpandButtonVisible(true);
            editor.setExpanded(true);
            editor.insertMention(QStringLiteral("usr1"),QStringLiteral("Alice"));

            auto inside=editor.textEdit()->textCursor();
            inside.setPosition(3);
            editor.textEdit()->setTextCursor(inside);

            UISE_TEST_CHECK(!editor.toolbar()->isButtonVisible(MessageEditorToolbarButton::RemoveLink));

            auto findFormatting=[](const std::vector<MenuItem>& items) -> const std::vector<MenuItem>*
            {
                for (const auto& item : items)
                {
                    if (item.id==static_cast<int>(MessageEditorMenuAction::Formatting))
                    {
                        return &item.children;
                    }
                }
                return nullptr;
            };
            auto hasRow=[](const std::vector<MenuItem>& items, MessageEditorMenuAction action)
            {
                for (const auto& item : items)
                {
                    if (item.id==static_cast<int>(action))
                    {
                        return true;
                    }
                }
                return false;
            };

            std::vector<MenuItem> captured;
            editor.setContextMenuHandler([&](std::vector<MenuItem>& items) { captured=items; });
            QMetaObject::invokeMethod(&editor,"showContextMenu",Q_ARG(QPoint,QPoint(0,0)));

            auto* formatting=findFormatting(captured);
            UISE_TEST_REQUIRE(formatting!=nullptr);
            UISE_TEST_CHECK(!hasRow(*formatting,MessageEditorMenuAction::RemoveLink));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestPasteStripsBakedColorsAndFonts)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;

            auto* mime=new QMimeData();
            mime->setHtml(QStringLiteral(
                "<html><body><p style=\"color:#1f2937;font-family:Calibri;font-size:14pt\">"
                "Hello <b>world</b></p></body></html>"
            ));
            mime->setText(QStringLiteral("Hello world"));
            QApplication::clipboard()->setMimeData(mime);

            editor.textEdit()->pasteFromClipboard();

            bool foundBakedFormat=false;
            bool foundBold=false;
            for (auto block=editor.textEdit()->document()->begin(); block.isValid(); block=block.next())
            {
                for (auto it=block.begin(); !it.atEnd(); ++it)
                {
                    const auto format=it.fragment().charFormat();
                    if (format.hasProperty(QTextFormat::ForegroundBrush)
                        || format.hasProperty(QTextFormat::FontFamilies)
                        || format.hasProperty(QTextFormat::FontPointSize))
                    {
                        foundBakedFormat=true;
                    }
                    if (format.fontWeight()>=QFont::Bold)
                    {
                        foundBold=true;
                    }
                }
            }

            // Non-lossy: the strip removes cosmetic paint only -- bold survives.
            UISE_TEST_CHECK(!foundBakedFormat);
            UISE_TEST_CHECK(foundBold);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestPasteFixesInvisibleTable)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;

            auto* mime=new QMimeData();
            mime->setHtml(QStringLiteral(
                "<html><body><table border=\"0\"><tr><td>A</td><td>B</td></tr></table></body></html>"
            ));
            mime->setText(QStringLiteral("A\tB"));
            QApplication::clipboard()->setMimeData(mime);

            editor.textEdit()->pasteFromClipboard();

            QTextTable* table=nullptr;
            auto* root=editor.textEdit()->document()->rootFrame();
            for (auto it=root->begin(); !it.atEnd(); ++it)
            {
                if (auto* candidate=qobject_cast<QTextTable*>(it.currentFrame()))
                {
                    table=candidate;
                    break;
                }
            }

            UISE_TEST_REQUIRE(table!=nullptr);
            UISE_TEST_CHECK_EQUAL(table->format().border(),1.0);
            UISE_TEST_CHECK(!table->format().borderCollapse());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestPasteNormalizesATableInAnEmptyDocumentToo)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            // Qt rebuilds the frame hierarchy only in QTextDocumentPrivate::finishEdit(), which
            // does nothing while an edit block is open -- so while insertFromMimeData() held one,
            // a table created by the paste was not yet among rootFrame()'s children and every
            // table fix walked straight past it. An ALREADY PRESENT table left the hierarchy
            // populated and hid the bug completely, which is how it was reported: insert a table
            // with the toolbar first and a pasted table is cleaned; paste into a fresh editor and
            // its cells keep their original fills.
            //
            // Measured with the block still open -- empty document: 0 tables found; document with
            // only text: 0; document with a table already in it: 2. So the state of the document
            // BEFORE the paste is the axis this has to be checked on, and an empty one is the case
            // that fails.
            auto pasteTableInto=[](MessageEditor& editor)
            {
                auto* mime=new QMimeData();
                mime->setHtml(QStringLiteral(
                    "<html><body><table border=\"0\">"
                    "<tr><td style=\"background-color:#b0b3b2;color:#1f2937\">A</td>"
                        "<td style=\"background-color:#d4d4d4\">B</td></tr>"
                    "<tr><td style=\"background-color:#f2f2f2\">C</td>"
                        "<td style=\"background-color:#ffffff\">D</td></tr>"
                    "</table></body></html>"
                ));
                mime->setText(QStringLiteral("A\tB\nC\tD"));
                QApplication::clipboard()->setMimeData(mime);

                editor.textEdit()->pasteFromClipboard();

                QTextTable* pasted=nullptr;
                auto* root=editor.textEdit()->document()->rootFrame();
                for (auto it=root->begin(); !it.atEnd(); ++it)
                {
                    if (auto* candidate=qobject_cast<QTextTable*>(it.currentFrame()))
                    {
                        pasted=candidate;
                    }
                }
                return pasted;
            };

            auto checkNormalized=[](QTextTable* pasted)
            {
                UISE_TEST_REQUIRE(pasted!=nullptr);
                UISE_TEST_CHECK_EQUAL(pasted->format().border(),1.0);
                UISE_TEST_CHECK(!pasted->format().borderCollapse());

                // The fills are the visible half: kept, they pair a light cell with palette-
                // coloured text, i.e. white on near-white in a dark theme.
                for (int row=0; row<pasted->rows(); ++row)
                {
                    for (int column=0; column<pasted->columns(); ++column)
                    {
                        auto cellFormat=pasted->cellAt(row,column).format();
                        UISE_TEST_CHECK(!cellFormat.hasProperty(QTextFormat::BackgroundBrush));
                    }
                }
            };

            // The case that regressed: nothing in the document at all.
            MessageEditor empty;
            checkNormalized(pasteTableInto(empty));

            // Text but no table -- also failed, so "a table exists" was never the real condition.
            MessageEditor withText;
            withText.loadText(QStringLiteral("hello"),TextFormat::Plain);
            auto textEnd=withText.textEdit()->textCursor();
            textEnd.movePosition(QTextCursor::End);
            withText.textEdit()->setTextCursor(textEnd);
            checkNormalized(pasteTableInto(withText));

            // The case that always worked, kept so a fix cannot trade one for the other.
            MessageEditor withTable;
            emit withTable.toolbar()->tableRequested(2,2);
            auto tableEnd=withTable.textEdit()->textCursor();
            tableEnd.movePosition(QTextCursor::End);
            withTable.textEdit()->setTextCursor(tableEnd);
            checkNormalized(pasteTableInto(withTable));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestPasteIsASingleUndoStep)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            // The normalization runs AFTER the insert's edit block closes (it has to -- see
            // TestPasteNormalizesATableInAnEmptyDocumentToo), so it must rejoin that block's undo
            // action rather than open one of its own. Otherwise the first Ctrl+Z after a paste
            // puts the baked colours back instead of taking the paste away.
            MessageEditor editor;
            editor.textEdit()->textCursor().insertText(QStringLiteral("typed"));
            const auto before=editor.text(TextFormat::Plain);

            auto* mime=new QMimeData();
            mime->setHtml(QStringLiteral(
                "<html><body><table border=\"0\">"
                "<tr><td style=\"background-color:#b0b3b2\">A</td></tr>"
                "</table></body></html>"
            ));
            mime->setText(QStringLiteral("A"));
            QApplication::clipboard()->setMimeData(mime);

            auto atEnd=editor.textEdit()->textCursor();
            atEnd.movePosition(QTextCursor::End);
            editor.textEdit()->setTextCursor(atEnd);
            editor.textEdit()->pasteFromClipboard();

            UISE_TEST_CHECK(editor.textEdit()->document()->availableUndoSteps()>0);

            editor.textEdit()->undo();
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Plain),before);

            // And what redo brings back is the NORMALIZED table, not the raw pasted one.
            editor.textEdit()->redo();

            QTextTable* table=nullptr;
            auto* root=editor.textEdit()->document()->rootFrame();
            for (auto it=root->begin(); !it.atEnd(); ++it)
            {
                if (auto* candidate=qobject_cast<QTextTable*>(it.currentFrame()))
                {
                    table=candidate;
                }
            }
            UISE_TEST_REQUIRE(table!=nullptr);
            UISE_TEST_CHECK(
                !table->cellAt(0,0).format().hasProperty(QTextFormat::BackgroundBrush));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestPasteConvertsPreToLiteralFence)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;

            auto* mime=new QMimeData();
            mime->setHtml(QStringLiteral(
                "<html><body><p>before</p><pre><code>int x = 1;</code></pre><p>after</p></body></html>"
            ));
            mime->setText(QStringLiteral("before\nint x = 1;\nafter"));
            QApplication::clipboard()->setMimeData(mime);

            editor.textEdit()->pasteFromClipboard();

            bool foundLiteralFence=false;
            bool foundPropertyBasedBlock=false;
            for (auto block=editor.textEdit()->document()->begin(); block.isValid(); block=block.next())
            {
                if (isFenceLine(block.text()))
                {
                    foundLiteralFence=true;
                }

                const auto bf=block.blockFormat();
                if (bf.hasProperty(QTextFormat::BlockCodeFence)
                    || !bf.stringProperty(QTextFormat::BlockCodeLanguage).isEmpty()
                    || bf.nonBreakableLines())
                {
                    foundPropertyBasedBlock=true;
                }
            }

            UISE_TEST_CHECK(foundLiteralFence);
            UISE_TEST_CHECK(!foundPropertyBasedBlock);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestPasteKeepsUndoStack)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;

            auto typed=editor.textEdit()->textCursor();
            typed.insertText(QStringLiteral("typed before paste"));
            editor.textEdit()->setTextCursor(typed);
            UISE_TEST_REQUIRE(editor.textEdit()->document()->isUndoAvailable());

            auto* mime=new QMimeData();
            mime->setHtml(QStringLiteral("<html><body><p>pasted</p></body></html>"));
            mime->setText(QStringLiteral("pasted"));
            QApplication::clipboard()->setMimeData(mime);

            editor.textEdit()->pasteFromClipboard();
            UISE_TEST_CHECK(editor.text(TextFormat::Plain).contains(QStringLiteral("pasted")));

            // The paste must NOT have wiped the history. QTextDocument::setUndoRedoEnabled(false)
            // CLEARS the undo stack outright (measured: one step before, zero after), so running
            // the normalization passes with undo suppressed -- which is right for a whole-document
            // load -- made Ctrl+Z after ANY paste a no-op, throwing away everything typed before.
            UISE_TEST_REQUIRE(editor.textEdit()->document()->isUndoAvailable());

            // And one undo takes the whole paste back out, normalization included, because it all
            // shares insertFromMimeData()'s own edit block.
            editor.textEdit()->undo();
            UISE_TEST_CHECK(!editor.text(TextFormat::Plain).contains(QStringLiteral("pasted")));
            UISE_TEST_CHECK(editor.text(TextFormat::Plain).contains(QStringLiteral("typed before paste")));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestHyperlinkDialogFitsItsHeightCeiling)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            Style::instance().applyStyleSheet();

            ModalHyperlinkDialog frame;
            frame.resize(700,600);

            UISE_TEST_REQUIRE(frame.openDialog(true,false));
            // QPointer, never auto* -- see the accessor's own declaration.
            auto dialog=frame.dialog();
            UISE_TEST_REQUIRE(!dialog.isNull());

            // ModalPopup::updateWidgetGeometry() caps the popup at maxHeightPercent() of the HOST
            // FRAME's rect even with auto-height on, so a low percentage does not make the box
            // tidier -- it clips it. Measured at the original 40%: a 220px host gave an 88px
            // popup and the two fields were squeezed into nothing.
            const auto ceiling=frame.height()*frame.maxHeightPercent()/100;
            UISE_TEST_CHECK(dialog->sizeHint().height()<=ceiling);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestInsertedLinkIsPaintedWithoutTouchingDocument)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            auto* textEdit=editor.textEdit();
            textEdit->setLinkColor(QColor(0x1A,0x6F,0xD4));

            editor.insertLink(QStringLiteral("https://example.com"),QStringLiteral("Example"));

            auto* document=textEdit->document();

            // The colour lands as a LAYOUT format, which is the whole point: an anchor otherwise
            // renders exactly like ordinary text (measured), and the blue an imported link showed
            // was baked into the DOCUMENT by Qt's importer -- frozen at its theme and leaking into
            // toHtml(). This is what makes a freshly inserted link visible as a link.
            const auto formats=document->firstBlock().layout()->formats();
            bool paintedLinkColor=false;
            for (const auto& range : formats)
            {
                if (range.format.foreground().color()==QColor(0x1A,0x6F,0xD4))
                {
                    paintedLinkColor=true;
                }
            }
            UISE_TEST_CHECK(paintedLinkColor);

            // ...and nowhere else: the document's own char formats stay clean, so nothing is
            // frozen at the current theme and no colour reaches the sent message.
            for (auto it=document->firstBlock().begin(); !it.atEnd(); ++it)
            {
                UISE_TEST_CHECK(!it.fragment().charFormat()
                                    .hasProperty(QTextFormat::ForegroundBrush));
            }
            UISE_TEST_CHECK(!editor.text(TextFormat::Html).contains(QStringLiteral("1a6fd4"),
                                                                    Qt::CaseInsensitive));
            UISE_TEST_CHECK_EQUAL_QSTR(
                editor.text(TextFormat::Markdown).trimmed(),
                QStringLiteral("[Example](https://example.com)")
            );
        }
    );
}

BOOST_AUTO_TEST_CASE(TestImportedLinkColorIsStripped)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.loadText(QStringLiteral("see [Example](https://example.com) here"),
                            TextFormat::Markdown);

            // Qt's markdown importer bakes foreground=#0000ff onto every anchor it reads. Left
            // alone that is the only reason an imported link looked like one -- and it is frozen
            // at import time, leaks into toHtml(), and overrides whatever linkColor a host set.
            bool anchorSeen=false;
            for (auto block=editor.textEdit()->document()->begin(); block.isValid();
                 block=block.next())
            {
                for (auto it=block.begin(); !it.atEnd(); ++it)
                {
                    const auto format=it.fragment().charFormat();
                    if (!format.isAnchor())
                    {
                        continue;
                    }
                    anchorSeen=true;
                    UISE_TEST_CHECK(!format.hasProperty(QTextFormat::ForegroundBrush));
                    // The anchor itself must survive the strip untouched.
                    UISE_TEST_CHECK_EQUAL_QSTR(format.anchorHref(),
                                               QStringLiteral("https://example.com"));
                }
            }
            UISE_TEST_CHECK(anchorSeen);
            UISE_TEST_CHECK(!editor.text(TextFormat::Html).contains(QStringLiteral("0000ff"),
                                                                    Qt::CaseInsensitive));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestNumbersStyleTablePastesAsTable)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            QSignalSpy attachments(&editor,&AbstractMessageEditor::attachmentsPasted);

            // A faithful replica of what macOS Numbers/Pages actually put on the pasteboard,
            // dumped from a real copy: the true table as text/html, a tab-separated text/plain,
            // and an image rendition whose data is ZERO BYTES -- which Qt still reports through
            // hasImage(). Judging on the image alone (mimeDataHasAttachments()) sent the whole
            // payload to the attachment flow and inserted nothing, which is how a copied
            // spreadsheet table used to reach this editor.
            // Markup copied VERBATIM from a real macOS Numbers copy (dumped off the pasteboard),
            // not a reconstruction -- the fill lives on the <td>, the text colour on a <font>
            // that repeats it in its own style attribute, and every cell carries a black border.
            auto* mime=new QMimeData();
            mime->setHtml(QStringLiteral(
                "<table cellspacing=\"0\" cellpadding=\"0\" style=\"border-collapse: collapse\">\n"
                "<tbody>\n<tr>\n"
                "<td valign=\"top\" style=\"width: 108.0px; height: 14.0px; "
                "background-color: #b0b3b2; border-style: solid; "
                "border-width: 1.0px 1.0px 1.0px 1.0px; "
                "border-color: #000000 #000000 #000000 #000000; "
                "padding: 4.0px 4.0px 4.0px 4.0px\">\n"
                "<p style=\"margin: 0.0px 0.0px 0.0px 0.0px\">"
                "<font face=\"Helvetica Neue\" size=\"2\" color=\"#000000\" "
                "style=\"font: 10.0px 'Helvetica Neue'; font-variant-ligatures: common-ligatures; "
                "color: #000000\"><b>11</b><b></b></font></p>\n</td>\n"
                "<td valign=\"top\" style=\"width: 108.0px; height: 14.0px; "
                "background-color: #b0b3b2; border-style: solid; "
                "border-width: 1.0px 1.0px 1.0px 1.0px; "
                "border-color: #000000 #000000 #000000 #000000; "
                "padding: 4.0px 4.0px 4.0px 4.0px\">\n"
                "<p style=\"margin: 0.0px 0.0px 0.0px 0.0px\">"
                "<font face=\"Helvetica Neue\" size=\"2\" color=\"#000000\" "
                "style=\"font: 10.0px 'Helvetica Neue'; color: #000000\">"
                "<b>12</b></font></p>\n</td>\n</tr>\n<tr>\n"
                "<td valign=\"top\" style=\"width: 108.0px; height: 13.0px; "
                "background-color: #d4d4d4; border-style: solid; "
                "border-width: 1.0px 1.0px 1.0px 1.0px; "
                "border-color: #000000 #000000 #000000 #000000; "
                "padding: 4.0px 4.0px 4.0px 4.0px\">\n"
                "<p style=\"margin: 0.0px 0.0px 0.0px 0.0px\">"
                "<font face=\"Helvetica Neue\" size=\"2\" color=\"#000000\" "
                "style=\"font: 10.0px 'Helvetica Neue'; color: #000000\">A</font></p>\n</td>\n"
                "<td valign=\"top\" style=\"width: 108.0px; height: 13.0px; "
                "border-style: solid; border-width: 1.0px 1.0px 1.0px 1.0px; "
                "border-color: #000000 #000000 #000000 #000000; "
                "padding: 4.0px 4.0px 4.0px 4.0px\">\n"
                "<p style=\"margin: 0.0px 0.0px 0.0px 0.0px\">"
                "<font face=\"Helvetica Neue\" size=\"2\" color=\"#000000\">Aaaa</font></p>\n"
                "</td>\n</tr>\n</tbody>\n</table>"
            ));
            mime->setText(QStringLiteral("11\t12\nA\tAaaa"));
            mime->setData(QStringLiteral("application/x-qt-image"),QByteArray());
            QApplication::clipboard()->setMimeData(mime);

            editor.textEdit()->pasteFromClipboard();

            UISE_TEST_CHECK_EQUAL(attachments.count(),0);

            QTextTable* table=nullptr;
            auto* root=editor.textEdit()->document()->rootFrame();
            for (auto it=root->begin(); !it.atEnd(); ++it)
            {
                if (auto* candidate=qobject_cast<QTextTable*>(it.currentFrame()))
                {
                    table=candidate;
                    break;
                }
            }
            UISE_TEST_REQUIRE(table!=nullptr);
            UISE_TEST_CHECK_EQUAL(table->rows(),2);
            UISE_TEST_CHECK_EQUAL(table->columns(),2);
            // ...and it went through the same normalization every other pasted table does.
            UISE_TEST_CHECK_EQUAL(table->format().border(),1.0);
            UISE_TEST_CHECK(!table->format().borderCollapse());

            // Including the PER-CELL borders and FILLS Numbers bakes in. Measured on the real
            // payload: every cell carries an explicit #000000 border, and 14 of 20 carry a
            // light fill (#b0b3b2/#d4d4d4/#f2f2f2) on the cell format AND on the block format
            // inside it. Leaving the fills while stripping the char foregrounds was the worst
            // of both worlds -- the text fell back to the palette, giving WHITE text on a
            // near-white cell in a dark theme. Nothing baked may survive, in either carrier.
            for (int row=0; row<table->rows(); ++row)
            {
                for (int column=0; column<table->columns(); ++column)
                {
                    const auto cell=table->cellAt(row,column);
                    const auto cellFormat=cell.format().toTableCellFormat();
                    UISE_TEST_CHECK(!cellFormat.hasProperty(QTextFormat::TableCellLeftBorderBrush));
                    UISE_TEST_CHECK(!cellFormat.hasProperty(QTextFormat::TableCellTopBorderBrush));
                    UISE_TEST_CHECK(!cellFormat.hasProperty(QTextFormat::TableCellLeftBorder));
                    UISE_TEST_CHECK(!cellFormat.hasProperty(QTextFormat::BackgroundBrush));

                    for (auto it=cell.begin(); !it.atEnd(); ++it)
                    {
                        const auto block=it.currentBlock();
                        if (!block.isValid())
                        {
                            continue;
                        }
                        UISE_TEST_CHECK(!block.blockFormat()
                                            .hasProperty(QTextFormat::BackgroundBrush));
                        for (auto fragmentIt=block.begin(); !fragmentIt.atEnd(); ++fragmentIt)
                        {
                            const auto charFormat=fragmentIt.fragment().charFormat();
                            UISE_TEST_CHECK(!charFormat
                                                .hasProperty(QTextFormat::ForegroundBrush));
                            UISE_TEST_CHECK(!charFormat
                                                .hasProperty(QTextFormat::BackgroundBrush));
                        }
                    }
                }
            }
        }
    );
}

// pressReturn() is the helper defined above (with the modifiers argument defaulting to none).

BOOST_AUTO_TEST_CASE(TestReturnKeepsOneBlockPerLine)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.setFinishOnEnter(false);

            auto cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("aa"));
            editor.textEdit()->setTextCursor(cursor);
            pressReturn(editor);
            cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("bb"));
            editor.textEdit()->setTextCursor(cursor);

            // ONE BLOCK PER LINE, and that is load-bearing: every block-level format (list,
            // heading, blockquote, code block, horizontal rule, indent) acts on a block, so a
            // message whose lines shared one block would apply a bullet to all of them at once.
            UISE_TEST_CHECK_EQUAL(editor.textEdit()->document()->blockCount(),2);

            // The export still spells that as ONE newline, not the blank line a block boundary
            // normally becomes -- mergeProseBlocksForExport() joins prose blocks on the export
            // clone, so markdownToHtml() renders "<p>aa<br/>bb</p>" and the composer and bubble
            // agree line for line.
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Markdown).trimmed(),
                                       QStringLiteral("aa\nbb"));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestBlockFormatAppliesToOneLineOnly)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.setFinishOnEnter(false);

            auto cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("aa"));
            editor.textEdit()->setTextCursor(cursor);
            pressReturn(editor);
            cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("list item"));
            editor.textEdit()->setTextCursor(cursor);

            emit editor.toolbar()->bulletListRequested(true);

            // Only the caret's own line becomes a list item. Regression test for exactly the
            // opposite: while Return inserted a soft break instead of a block, every line shared
            // one block and the bullet swallowed all of them.
            auto* document=editor.textEdit()->document();
            UISE_TEST_REQUIRE_EQUAL(document->blockCount(),2);
            UISE_TEST_CHECK(document->firstBlock().textList()==nullptr);
            UISE_TEST_CHECK(document->lastBlock().textList()!=nullptr);

            const auto markdown=editor.text(TextFormat::Markdown);
            UISE_TEST_CHECK(markdown.contains(QStringLiteral("- list item")));
            UISE_TEST_CHECK(!markdown.contains(QStringLiteral("- aa")));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestTwoReturnsGiveABlankLineThatSurvives)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.setFinishOnEnter(false);

            auto cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("aa"));
            editor.textEdit()->setTextCursor(cursor);
            pressReturn(editor);
            pressReturn(editor);
            cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("bb"));
            editor.textEdit()->setTextCursor(cursor);

            const auto markdown=editor.text(TextFormat::Markdown);
            UISE_TEST_CHECK_EQUAL_QSTR(markdown.trimmed(),
                                       QStringLiteral("aa\n%1\nbb").arg(QChar(0x200b)));

            // ...and it survives the Markdown round trip, which is what it exists for.
            editor.setMessageEditingMode(MessageEditingMode::Markdown);
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Markdown).trimmed(),
                                       markdown.trimmed());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestLineBreaksSurviveTheMarkdownRoundTrip)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.loadText(QStringLiteral("aa\nbb\ncc"),TextFormat::Markdown);

            // setMarkdown() follows CommonMark, where a single newline inside a paragraph is a
            // SPACE -- measured, "aa\nbb" comes back as one block reading "aa bb", so a typed
            // line break was destroyed on re-import. markdownWithParagraphPerLine() gives each
            // line its own block again.
            UISE_TEST_CHECK_EQUAL(editor.textEdit()->document()->blockCount(),3);
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Markdown).trimmed(),
                                       QStringLiteral("aa\nbb\ncc"));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestBlankLinesSurviveMarkdownRoundTrip)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);

            auto cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("Hello"));
            cursor.insertBlock();
            cursor.insertBlock();
            cursor.insertText(QStringLiteral("World"));
            editor.textEdit()->setTextCursor(cursor);

            const auto blocksBefore=editor.textEdit()->document()->blockCount();
            UISE_TEST_REQUIRE_EQUAL(blocksBefore,3);

            // qtextmarkdownwriter writes NOTHING for an empty block, so without help the blank
            // line simply ceases to exist -- measured, 3 blocks in and 2 out, which is what made
            // two tables weld themselves together after a Markdown round trip. Exported as a
            // NO-BREAK SPACE paragraph it survives, the same trick the paragraph indent uses.
            const auto markdown=editor.text(TextFormat::Markdown);
            UISE_TEST_CHECK(markdown.contains(QChar(0x200b)));

            editor.setMessageEditingMode(MessageEditingMode::Markdown);
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            UISE_TEST_CHECK_EQUAL(editor.textEdit()->document()->blockCount(),blocksBefore);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestBlankLineExportLeavesTheLiveDocumentAlone)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);

            auto cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("Hello"));
            cursor.insertBlock();
            cursor.insertBlock();
            cursor.insertText(QStringLiteral("World"));
            editor.textEdit()->setTextCursor(cursor);

            const auto undoBefore=editor.textEdit()->document()->availableUndoSteps();

            UISE_TEST_CHECK(editor.text(TextFormat::Markdown).contains(QChar(0x200b)));

            // The markers exist only in the exported COPY: an export must never edit what the user
            // is typing, nor push anything onto their undo stack.
            UISE_TEST_CHECK(!editor.textEdit()->document()->toRawText().contains(QChar(0x200b)));
            UISE_TEST_CHECK_EQUAL(editor.textEdit()->document()->availableUndoSteps(),undoBefore);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestTableOnlyMessageGainsNoLeadingBlankLine)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);

            emit editor.toolbar()->tableRequested(1,2);

            // A QTextDocument always carries an empty block before a leading table, and the user
            // cannot delete it -- so it is structure, not a blank line anybody typed. Filling it
            // would put a blank line above every message that merely starts with a table.
            const auto markdown=editor.text(TextFormat::Markdown);
            UISE_TEST_CHECK(!markdown.trimmed().startsWith(QChar(0x200b)));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestBlankLineInsideCodeFenceIsNotFilled)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.textEdit()->setPlainText(QStringLiteral("```\ncode\n\nmore\n```"));

            // A marker inside a fence would be a character injected into the user's code.
            const auto markdown=editor.text(TextFormat::Markdown);
            UISE_TEST_CHECK(!markdown.contains(QChar(0x200b)));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestNoBlankLineMarkerNextToATable)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);

            auto cursor=editor.textEdit()->textCursor();
            cursor.insertText(QStringLiteral("cc"));
            cursor.insertBlock();
            editor.textEdit()->setTextCursor(cursor);
            emit editor.toolbar()->tableRequested(2,2);

            // A Return pressed to get OUT of the paragraph above a table is not a blank line the
            // author wanted, and a table does not need one to stand apart -- messagetext.css gives
            // it its own margins. Marking it produced a doubled gap: the margin AND a blank line.
            const auto markdown=editor.text(TextFormat::Markdown);
            UISE_TEST_CHECK(!markdown.contains(QChar(0x200b)));

            // ...while a blank line between two ordinary lines is still preserved.
            MessageEditor plain;
            plain.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            auto plainCursor=plain.textEdit()->textCursor();
            plainCursor.insertText(QStringLiteral("aa"));
            plainCursor.insertBlock();
            plainCursor.insertBlock();
            plainCursor.insertText(QStringLiteral("bb"));
            plain.textEdit()->setTextCursor(plainCursor);
            UISE_TEST_CHECK(plain.text(TextFormat::Markdown).contains(QChar(0x200b)));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestExportCollapsesRedundantBlankLines)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);

            emit editor.toolbar()->tableRequested(2,2);
            auto cursor=editor.textEdit()->textCursor();
            cursor.movePosition(QTextCursor::End);
            editor.textEdit()->setTextCursor(cursor);
            emit editor.toolbar()->tableRequested(2,2);

            // Qt's own writer puts a bare extra newline in front of every table, so two adjacent
            // tables showed TWO blank source lines between them before anything was authored --
            // which is most of why a single authored blank line looked so large in Markdown mode.
            // One blank line separates any two block constructs; more mean the same thing.
            const auto markdown=editor.text(TextFormat::Markdown);
            UISE_TEST_CHECK(!markdown.contains(QStringLiteral("\n\n\n")));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestTableStaysVisibleAcrossModeRoundTrip)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);

            emit editor.toolbar()->tableRequested(2,2);

            auto findTable=[&]() -> QTextTable*
            {
                auto* root=editor.textEdit()->document()->rootFrame();
                for (auto it=root->begin(); !it.atEnd(); ++it)
                {
                    if (auto* candidate=qobject_cast<QTextTable*>(it.currentFrame()))
                    {
                        return candidate;
                    }
                }
                return nullptr;
            };

            auto* table=findTable();
            UISE_TEST_REQUIRE(table!=nullptr);
            UISE_TEST_CHECK_EQUAL(table->format().border(),1.0);

            // A mode round trip rebuilds the document through setMarkdown(), and Qt's importer
            // gives the re-created table border=0 with borderCollapse ON -- which paints nothing
            // at all. Normalizing only on the paste path is what made a table lose its grid the
            // moment the editor was switched to Markdown and back.
            editor.setMessageEditingMode(MessageEditingMode::Markdown);
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);

            table=findTable();
            UISE_TEST_REQUIRE(table!=nullptr);
            UISE_TEST_CHECK_EQUAL(table->format().border(),1.0);
            UISE_TEST_CHECK(!table->format().borderCollapse());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestImageOnlyPasteStillGoesToAttachments)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            QSignalSpy attachments(&editor,&AbstractMessageEditor::attachmentsPasted);

            // The other side of the same rule: image bits with no renderable text (a screenshot,
            // or a browser's "copy image", whose HTML is a lone <img> that renders to nothing but
            // a U+FFFC object replacement character) must still reach the attachment flow.
            auto* mime=new QMimeData();
            mime->setHtml(QStringLiteral("<meta charset='utf-8'><img src=\"https://ex.com/cat.png\">"));
            QImage image(4,4,QImage::Format_ARGB32);
            image.fill(Qt::red);
            mime->setImageData(image);
            QApplication::clipboard()->setMimeData(mime);

            editor.textEdit()->pasteFromClipboard();

            UISE_TEST_CHECK_EQUAL(attachments.count(),1);
            UISE_TEST_CHECK(editor.isEmpty());
        }
    );
}

/**************************** emoji ****************************/

BOOST_AUTO_TEST_CASE(TestInsertEmojiMarkdownModeInsertsCharacter)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Markdown);
            editor.insertEmoji(QStringLiteral("thumbsup"));

            // That mode's document IS markdown source, so the payload is the literal character,
            // inserted verbatim with no escaping of any kind.
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Markdown).trimmed(),thumbsUpChar());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestInsertEmojiWysiwygExportsAsCharacter)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.insertEmoji(QStringLiteral("thumbsup"));

            // The document holds an IMAGE...
            UISE_TEST_CHECK(hasEmojiImage(editor));

            // ...but a DEFAULT-pack one exports as the plain character: it says the same thing in
            // a form every client understands. Specifically NOT "![...](...)", and above all not
            // Qt's "![image](...)" empty-alt-text default.
            const auto md=editor.text(TextFormat::Markdown).trimmed();
            UISE_TEST_CHECK_EQUAL_QSTR(md,thumbsUpChar());
            UISE_TEST_CHECK(!md.contains(QStringLiteral("![")));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestInsertEmojiWysiwygPlainTextIsNotObjectReplacement)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.insertEmoji(QStringLiteral("thumbsup"));

            // toRawText() renders an embedded image as U+FFFC OBJECT REPLACEMENT CHARACTER, so
            // without plainTextWithEmoji() the Plain leg would silently drop the emoji entirely.
            const auto plain=editor.text(TextFormat::Plain).trimmed();
            UISE_TEST_CHECK_EQUAL_QSTR(plain,thumbsUpChar());
            UISE_TEST_CHECK(!plain.contains(QChar(0xFFFC)));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestInsertEmojiPlaintextModeIsNoOp)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Plaintext);
            editor.insertEmoji(QStringLiteral("thumbsup"));

            // Refused outright: there is no way to carry an image, and writing the character
            // instead would contradict the button being hidden in this mode.
            UISE_TEST_CHECK(editor.isEmpty());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestInsertEmojiUnknownIdIsNoOp)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.insertEmoji(QStringLiteral("no-such-icon"));
            UISE_TEST_CHECK(editor.isEmpty());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestInsertEmojiReplacesSelection)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Markdown);
            editor.loadText(QStringLiteral("replace me"),TextFormat::Plain);
            editor.selectAll();
            editor.insertEmoji(QStringLiteral("thumbsup"));

            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Markdown).trimmed(),thumbsUpChar());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestInsertEmojiRefusedInsideCodeBlock)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.loadText(QStringLiteral("```\ncode\n```"),TextFormat::Markdown);
            auto cursor=editor.textEdit()->textCursor();
            cursor.movePosition(QTextCursor::Start);
            cursor.movePosition(QTextCursor::Down);
            editor.textEdit()->setTextCursor(cursor);

            editor.insertEmoji(QStringLiteral("thumbsup"));

            // A markdown image is not backslash-escaped the way fence content is, so
            // restoreCodeFences() could not safely unescape it -- the same refusal insertLink()
            // makes, for the same measured reason.
            UISE_TEST_CHECK(!hasEmojiImage(editor));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestEmojiSurvivesWysiwygMarkdownRoundTripAndStaysDisplayable)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.insertEmoji(QStringLiteral("thumbsup"));
            UISE_TEST_CHECK(hasEmojiImage(editor));

            editor.setMessageEditingMode(MessageEditingMode::Markdown);
            // On the way out the image became the plain character, which is what Markdown mode
            // shows and edits.
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Markdown).trimmed(),thumbsUpChar());

            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);

            // Back in WYSIWYG it is an image again -- and, the actual regression guard, a
            // DISPLAYABLE one. setMarkdown() restores neither the size nor the document resource,
            // so without normalizeImportedEmoji() this is Qt's 16px broken-file icon.
            UISE_TEST_CHECK(hasEmojiImage(editor));

            const auto src=emojiSrc(QStringLiteral("thumbsup"));
            const auto resource=editor.textEdit()->document()->resource(
                QTextDocument::ImageResource,QUrl(src));
            UISE_TEST_CHECK(resource.isValid());
            UISE_TEST_CHECK(!resource.value<QPixmap>().isNull());

            // And it still exports as the character, so the trip is stable rather than merely
            // survivable.
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Markdown).trimmed(),thumbsUpChar());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestInsertSameEmojiRepeatedlyExportsAllOfThem)
{
    // Regression test: the SAME emoji inserted several times in a row used to collapse to one
    // on export. Qt's QTextDocumentPrivate::unite() merges the repeated insertions -- identical
    // QTextImageFormat, contiguous string positions -- into a single QTextFragment carrying
    // several U+FFFC characters rather than several fragments, and replaceEmojiImagesForExport()
    // used to replace that whole fragment with just ONE emoji character.
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.insertEmoji(QStringLiteral("thumbsup"));
            editor.insertEmoji(QStringLiteral("thumbsup"));
            editor.insertEmoji(QStringLiteral("thumbsup"));

            // Still displayed as three embedded objects, not merged away in the editor itself.
            UISE_TEST_CHECK_EQUAL(emojiImageCount(editor),3);

            const auto expected=thumbsUpChar()+thumbsUpChar()+thumbsUpChar();
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Markdown).trimmed(),expected);

            // The TextFormat::Plain leg goes through a separate replacement pass
            // (plainTextWithEmoji()) and must not lose any of them either, nor leave any
            // unresolved U+FFFC behind.
            const auto plain=editor.text(TextFormat::Plain).trimmed();
            UISE_TEST_CHECK_EQUAL_QSTR(plain,expected);
            UISE_TEST_CHECK(!plain.contains(QChar(0xFFFC)));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestInsertDifferentEmojiAdjacentExportsBothSeparately)
{
    // Companion to TestInsertSameEmojiRepeatedlyExportsAllOfThem: two DIFFERENT emoji inserted
    // back to back never shared a format in the first place, so they were never at risk of being
    // merged by Qt -- this guards that the fix above did not mask the real merge condition behind
    // a coincidence.
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.insertEmoji(QStringLiteral("thumbsup"));
            editor.insertEmoji(QStringLiteral("heart"));

            UISE_TEST_CHECK_EQUAL(emojiImageCount(editor),2);
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Markdown).trimmed(),
                                       thumbsUpChar()+heartChar());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestRepeatedEmojiSurvivesWysiwygMarkdownRoundTrip)
{
    // The normalizeImportedEmoji() counterpart of TestInsertSameEmojiRepeatedlyExportsAllOfThem:
    // a run of identical emoji IMAGES re-imported from markdown must reconstitute as that many
    // images, not collapse to one the way a merged multi-object fragment would if
    // normalizeImportedEmoji() only ever inserted a single replacement image per fragment.
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.insertEmoji(QStringLiteral("thumbsup"));
            editor.insertEmoji(QStringLiteral("thumbsup"));
            editor.insertEmoji(QStringLiteral("thumbsup"));
            UISE_TEST_CHECK_EQUAL(emojiImageCount(editor),3);

            editor.setMessageEditingMode(MessageEditingMode::Markdown);
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);

            UISE_TEST_CHECK_EQUAL(emojiImageCount(editor),3);
            const auto expected=thumbsUpChar()+thumbsUpChar()+thumbsUpChar();
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Markdown).trimmed(),expected);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestTypedEmojiCharacterBecomesImageInWysiwyg)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Markdown);
            editor.loadText(thumbsUpChar(),TextFormat::Plain);

            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);

            // A character typed with the OS picker must look the same in the composer as one
            // picked from the gallery -- otherwise the same emoji renders two different ways side
            // by side. The export is unaffected either way.
            UISE_TEST_CHECK(hasEmojiImage(editor));
            UISE_TEST_CHECK_EQUAL_QSTR(editor.text(TextFormat::Markdown).trimmed(),thumbsUpChar());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestHasEmojiIsFalseForOrdinaryText)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            UISE_TEST_CHECK(!editor.hasEmoji());   // empty

            editor.loadText(QStringLiteral("just some plain text"),TextFormat::Plain);
            UISE_TEST_CHECK(!editor.hasEmoji());

            editor.clear();
            editor.setMessageEditingMode(MessageEditingMode::Markdown);
            editor.loadText(QStringLiteral("**bold** _formatting_ typed by hand"),TextFormat::Markdown);
            UISE_TEST_CHECK(!editor.hasEmoji());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestHasEmojiIsTrueForGalleryInsertedImage)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.insertEmoji(QStringLiteral("thumbsup"));

            UISE_TEST_CHECK(hasEmojiImage(editor));
            UISE_TEST_CHECK(editor.hasEmoji());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestHasEmojiIsTrueForLiteralCharacterInMarkdownMode)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Markdown);
            // insertEmoji() in Markdown mode writes the literal character -- see
            // TestInsertEmojiMarkdownModeInsertsCharacter -- so this also covers a character typed
            // with the OS picker, which lands in the document the same way.
            editor.insertEmoji(QStringLiteral("thumbsup"));

            UISE_TEST_CHECK(editor.hasEmoji());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestEmojiButtonVisibilityFollowsModeAndOptIn)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.show();

            // Default off, like every other opt-in on this class.
            UISE_TEST_CHECK(!editor.emojiButton()->isVisible());

            editor.setEmojiButtonVisible(true);
            UISE_TEST_CHECK(editor.emojiButton()->isVisible());

            editor.setMessageEditingMode(MessageEditingMode::Markdown);
            UISE_TEST_CHECK(editor.emojiButton()->isVisible());

            // Hidden in Plaintext even though the opt-in is still on -- that mode cannot express
            // an emoji at all.
            editor.setMessageEditingMode(MessageEditingMode::Plaintext);
            UISE_TEST_CHECK(!editor.emojiButton()->isVisible());

            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            UISE_TEST_CHECK(editor.emojiButton()->isVisible());

            editor.setEmojiButtonVisible(false);
            UISE_TEST_CHECK(!editor.emojiButton()->isVisible());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestEmojiGalleryOpenCloseKeepsButtonInSync)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setEmojiButtonVisible(true);
            editor.show();

            UISE_TEST_CHECK(!editor.isEmojiGalleryOpen());
            UISE_TEST_CHECK(!editor.emojiButton()->isChecked());

            editor.openEmojiGallery();
            UISE_TEST_CHECK(editor.isEmojiGalleryOpen());
            UISE_TEST_CHECK(editor.emojiButton()->isChecked());

            // The "chat page became inactive" path a host owns.
            editor.closeEmojiGallery();
            UISE_TEST_CHECK(!editor.isEmojiGalleryOpen());
            UISE_TEST_CHECK(!editor.emojiButton()->isChecked());

            // Switching to a mode that cannot use it closes it too.
            editor.openEmojiGallery();
            UISE_TEST_CHECK(editor.isEmojiGalleryOpen());
            editor.setMessageEditingMode(MessageEditingMode::Plaintext);
            UISE_TEST_CHECK(!editor.isEmojiGalleryOpen());
            UISE_TEST_CHECK(!editor.emojiButton()->isChecked());

            // And the picker never opens in Plaintext in the first place.
            editor.openEmojiGallery();
            UISE_TEST_CHECK(!editor.isEmojiGalleryOpen());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestHoverOpenedGalleryLeavesButtonUnchecked)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setEmojiButtonVisible(true);
            editor.show();

            // The hover form. The button must stay UNCHECKED -- the rule is "hovering an
            // UNCHECKED button shows the gallery", which would disable itself on first use if
            // hovering checked the button.
            editor.openEmojiGallery(false);
            UISE_TEST_CHECK(editor.isEmojiGalleryOpen());
            UISE_TEST_CHECK(!editor.isEmojiGalleryPinned());
            UISE_TEST_CHECK(!editor.emojiButton()->isChecked());

            // The click form pins it, and only then does the button read as checked.
            editor.openEmojiGallery();
            UISE_TEST_CHECK(editor.isEmojiGalleryOpen());
            UISE_TEST_CHECK(editor.isEmojiGalleryPinned());
            UISE_TEST_CHECK(editor.emojiButton()->isChecked());

            editor.closeEmojiGallery();
            UISE_TEST_CHECK(!editor.isEmojiGalleryOpen());
            UISE_TEST_CHECK(!editor.isEmojiGalleryPinned());
            UISE_TEST_CHECK(!editor.emojiButton()->isChecked());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestOpeningAnAlreadyOpenGalleryOnlyPinsIt)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setEmojiButtonVisible(true);
            editor.show();

            editor.openEmojiGallery(false);
            UISE_TEST_CHECK(!editor.isEmojiGalleryPinned());

            // Pinning is one-way while it is up: a second unpinned request must not UNPIN a
            // gallery the user has already committed to by clicking.
            editor.openEmojiGallery();
            UISE_TEST_CHECK(editor.isEmojiGalleryPinned());
            editor.openEmojiGallery(false);
            UISE_TEST_CHECK(editor.isEmojiGalleryPinned());
            UISE_TEST_CHECK(editor.emojiButton()->isChecked());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestEmojiGalleryPinSurvivesHideAndReopensOnShow)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setEmojiButtonMode(EmojiButtonMode::Pin);
            editor.setEmojiButtonVisible(true);
            editor.show();

            editor.openEmojiGallery();
            UISE_TEST_CHECK(editor.isEmojiGalleryPinned());

            auto* dialog=editor.findChild<FloatingEmojiGalleryDialog*>();
            UISE_TEST_REQUIRE(dialog!=nullptr);
            UISE_TEST_CHECK(dialog->isVisible());

            // Hiding the composer (e.g. a chat page going into the cache) closes the picker --
            // but is NOT a user dismissal, so the pin must survive it.
            editor.hide();
            UISE_TEST_CHECK(!editor.isEmojiGalleryOpen());
            // The close itself is deferred one event-loop turn (see releaseEmojiGallery()), to
            // give another composer in the same window a chance to claim the dialog first.
            QApplication::processEvents();
            // The frame itself, not merely the "open for me" flag above -- this is the exact
            // regression releaseEmojiGallery() had: emojiDialogOpen cleared eagerly while the
            // dialog stayed on screen.
            UISE_TEST_CHECK(!dialog->isVisible());

            // Showing it again re-opens the picker, deferred one event-loop turn (see
            // MessageEditor::showEvent()).
            editor.show();
            QApplication::processEvents();
            UISE_TEST_CHECK(editor.isEmojiGalleryOpen());
            UISE_TEST_CHECK(editor.isEmojiGalleryPinned());
            UISE_TEST_CHECK(editor.emojiButton()->isChecked());
            UISE_TEST_CHECK(dialog->isVisible());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestEmojiGalleryPinnedChangedSignal)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setEmojiButtonMode(EmojiButtonMode::Pin);
            editor.setEmojiButtonVisible(true);
            editor.show();

            QSignalSpy spy(&editor,&AbstractMessageEditor::emojiGalleryPinnedChanged);

            // Hover-open never pins, so never emits.
            editor.openEmojiGallery(false);
            UISE_TEST_CHECK(spy.isEmpty());

            // A click on the emoji button promotes the hovered gallery -- a genuine user gesture.
            editor.emojiButton()->click();
            UISE_TEST_REQUIRE_EQUAL(spy.count(),1);
            UISE_TEST_CHECK(spy.takeFirst().at(0).toBool());
            UISE_TEST_CHECK(editor.isEmojiGalleryPinned());

            // Clicking again closes it -- also a user gesture, and clears the pin.
            editor.emojiButton()->click();
            UISE_TEST_REQUIRE_EQUAL(spy.count(),1);
            UISE_TEST_CHECK(!spy.takeFirst().at(0).toBool());
            UISE_TEST_CHECK(!editor.isEmojiGalleryPinned());

            // A host push (setEmojiGalleryPinned(), what ChatPage uses to apply the persisted
            // app-wide setting) never echoes back -- it is the host's OWN write.
            editor.setEmojiGalleryPinned(true);
            UISE_TEST_CHECK(spy.isEmpty());
            UISE_TEST_CHECK(editor.isEmojiGalleryPinned());

            editor.setEmojiGalleryPinned(false);
            UISE_TEST_CHECK(spy.isEmpty());
            UISE_TEST_CHECK(!editor.isEmojiGalleryPinned());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestSetEmojiGalleryPinnedOnHiddenEditorOnlyRemembers)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setEmojiButtonMode(EmojiButtonMode::Pin);
            editor.setEmojiButtonVisible(true);
            // Deliberately never shown -- mirrors a cached chat page's composer that is not the
            // current one, which is exactly the case setEmojiGalleryPinned()'s own doc comment
            // describes.

            editor.setEmojiGalleryPinned(true);
            UISE_TEST_CHECK(!editor.isEmojiGalleryOpen());
            // Nothing to claim without a window to anchor against -- isEmojiGalleryPinned() is
            // openDialog&&pinned, so it reads false until the picker actually opens.
            UISE_TEST_CHECK(!editor.isEmojiGalleryPinned());

            editor.show();
            QApplication::processEvents();
            UISE_TEST_CHECK(editor.isEmojiGalleryOpen());
            UISE_TEST_CHECK(editor.isEmojiGalleryPinned());
        }
    );
}

namespace {

//! The gallery's close runs behind a fade, so "closed" is reached a few event-loop turns later.
bool waitEmojiGalleryClosed(const MessageEditor& editor)
{
    QElapsedTimer timer;
    timer.start();
    while (editor.isEmojiGalleryOpen() && timer.elapsed()<1000)
    {
        QApplication::processEvents(QEventLoop::AllEvents,20);
    }
    return !editor.isEmojiGalleryOpen();
}

//! A left-button press delivered through QCoreApplication::sendEvent(), which -- unlike
//! QApplication::notify() as QTest uses it -- runs the application-wide event filters the
//! gallery's outside-click dismissal is installed as.
void pressMouseOn(QWidget* widget)
{
    const QPointF local(2,2);
    QMouseEvent press(QEvent::MouseButtonPress,local,widget->mapToGlobal(local),
                      Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
    QCoreApplication::sendEvent(widget,&press);
}

}

BOOST_AUTO_TEST_CASE(TestEmojiButtonModeDefaultsToDropdown)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            UISE_TEST_CHECK(editor.emojiButtonMode()==EmojiButtonMode::Dropdown);

            editor.setEmojiButtonMode(EmojiButtonMode::Pin);
            UISE_TEST_CHECK(editor.emojiButtonMode()==EmojiButtonMode::Pin);
        }
    );
}

BOOST_AUTO_TEST_CASE(TestDropdownClickOpensLatchedAndClickAgainCloses)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setEmojiButtonVisible(true);
            editor.show();

            editor.emojiButton()->click();
            UISE_TEST_CHECK(editor.isEmojiGalleryOpen());
            UISE_TEST_CHECK(editor.isEmojiGalleryPinned());
            UISE_TEST_CHECK(editor.emojiButton()->isChecked());

            auto* dialog=editor.findChild<FloatingEmojiGalleryDialog*>();
            UISE_TEST_REQUIRE(dialog!=nullptr);
            UISE_TEST_CHECK(dialog->isAutoCloseOnOutsideClick());
            UISE_TEST_CHECK(dialog->outsideClickIgnoredWidget()==editor.emojiButton());

            // A drop-down toggles: the second click dismisses it.
            editor.emojiButton()->click();
            UISE_TEST_CHECK(waitEmojiGalleryClosed(editor));
            UISE_TEST_CHECK(!editor.emojiButton()->isChecked());
            // The frame is shared: the dismissal must not leak into the next, hover-opened, open.
            UISE_TEST_CHECK(!dialog->isAutoCloseOnOutsideClick());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestDropdownClickOnHoverOpenedGalleryLatchesIt)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setEmojiButtonVisible(true);
            editor.show();

            editor.openEmojiGallery(false);
            auto* dialog=editor.findChild<FloatingEmojiGalleryDialog*>();
            UISE_TEST_REQUIRE(dialog!=nullptr);
            UISE_TEST_CHECK(!editor.isEmojiGalleryPinned());
            UISE_TEST_CHECK(!dialog->isAutoCloseOnOutsideClick());

            editor.emojiButton()->click();
            UISE_TEST_CHECK(editor.isEmojiGalleryOpen());
            UISE_TEST_CHECK(editor.isEmojiGalleryPinned());
            UISE_TEST_CHECK(dialog->isAutoCloseOnOutsideClick());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestDropdownNeverReportsOrRemembersAPin)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setEmojiButtonVisible(true);
            editor.show();

            QSignalSpy spy(&editor,&AbstractMessageEditor::emojiGalleryPinnedChanged);

            editor.emojiButton()->click();
            UISE_TEST_CHECK(editor.isEmojiGalleryPinned());
            editor.emojiButton()->click();
            UISE_TEST_CHECK(waitEmojiGalleryClosed(editor));
            UISE_TEST_CHECK(spy.isEmpty());

            // A host's pin push has nothing to apply to.
            editor.setEmojiGalleryPinned(true);
            QApplication::processEvents();
            UISE_TEST_CHECK(!editor.isEmojiGalleryOpen());

            // A latch does not come back when the composer is shown again.
            editor.emojiButton()->click();
            UISE_TEST_CHECK(editor.isEmojiGalleryOpen());
            editor.hide();
            QApplication::processEvents();
            editor.show();
            QApplication::processEvents();
            UISE_TEST_CHECK(!editor.isEmojiGalleryOpen());
            UISE_TEST_CHECK(!editor.emojiButton()->isChecked());
            UISE_TEST_CHECK(spy.isEmpty());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestDropdownClosesOnOutsidePressButNotOnTheButton)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setEmojiButtonVisible(true);
            editor.show();

            editor.emojiButton()->click();
            UISE_TEST_CHECK(editor.isEmojiGalleryOpen());
            // The press that opens a frame is suppressed for one event-loop turn; get past it.
            QApplication::processEvents();

            // The trigger is exempt: its own click decides, a press on it must not race that.
            pressMouseOn(editor.emojiButton());
            QApplication::processEvents();
            UISE_TEST_CHECK(editor.isEmojiGalleryOpen());

            // Anywhere else in the application is "outside".
            pressMouseOn(&editor);
            UISE_TEST_CHECK(waitEmojiGalleryClosed(editor));
            UISE_TEST_CHECK(!editor.emojiButton()->isChecked());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestHoverOpenedDropdownGalleryIgnoresOutsidePress)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setEmojiButtonVisible(true);
            editor.show();

            // Hover-open is unchanged by the mode: it is dismissed by the pointer leaving (the
            // poll), not by a press elsewhere.
            editor.openEmojiGallery(false);
            QApplication::processEvents();
            pressMouseOn(&editor);
            QApplication::processEvents();
            UISE_TEST_CHECK(editor.isEmojiGalleryOpen());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestSwitchingEmojiButtonModeClosesTheGalleryWithoutReporting)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            MessageEditor editor;
            editor.setEmojiButtonMode(EmojiButtonMode::Pin);
            editor.setEmojiButtonVisible(true);
            editor.show();

            editor.emojiButton()->click();
            UISE_TEST_CHECK(editor.isEmojiGalleryPinned());

            QSignalSpy spy(&editor,&AbstractMessageEditor::emojiGalleryPinnedChanged);
            editor.setEmojiButtonMode(EmojiButtonMode::Dropdown);
            UISE_TEST_CHECK(waitEmojiGalleryClosed(editor));
            UISE_TEST_CHECK(!editor.isEmojiGalleryPinned());
            UISE_TEST_CHECK(!editor.emojiButton()->isChecked());
            UISE_TEST_CHECK(spy.isEmpty());
        }
    );
}

//! task-emoji-gallery-shared-per-window.md: two composers sharing one top-level window share ONE
//! gallery dialog rather than one each, so a chat switch between them hands it off in place --
//! no fade, no re-anchor, and any position the user dragged it to survives exactly.
BOOST_AUTO_TEST_CASE(TestEmojiGallerySharedAcrossComposersInSameWindow)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            QWidget window;
            auto* layout=Layout::vertical(&window);
            auto* editorA=new MessageEditor(&window);
            auto* editorB=new MessageEditor(&window);
            layout->addWidget(editorA);
            layout->addWidget(editorB);
            editorA->setEmojiButtonMode(EmojiButtonMode::Pin);
            editorB->setEmojiButtonMode(EmojiButtonMode::Pin);
            editorA->setEmojiButtonVisible(true);
            editorB->setEmojiButtonVisible(true);
            editorB->hide();
            window.show();

            editorA->openEmojiGallery();
            UISE_TEST_CHECK(editorA->isEmojiGalleryPinned());
            UISE_TEST_CHECK(!editorB->isEmojiGalleryOpen());

            // A's composer is hidden (e.g. its chat page was switched away from) while B's is
            // shown -- the ordinary chat-switch sequence. Both editors share window(), so B's
            // remembered pin claims the SAME dialog A just had, synchronously (no anchor needed,
            // see showEvent()'s own doc comment), rather than opening a second one of its own.
            editorB->setEmojiGalleryPinned(true);
            editorA->hide();
            editorB->show();

            UISE_TEST_CHECK(!editorA->isEmojiGalleryOpen());
            UISE_TEST_CHECK(editorB->isEmojiGalleryOpen());
            UISE_TEST_CHECK(editorB->isEmojiGalleryPinned());
            UISE_TEST_CHECK(editorB->emojiButton()->isChecked());

            auto* dialog=window.findChild<FloatingEmojiGalleryDialog*>();
            UISE_TEST_REQUIRE(dialog!=nullptr);
            UISE_TEST_CHECK(dialog->isVisible());

            // A's own hide() scheduled a deferred close (releaseEmojiGallery()) that has not run
            // yet -- let it run now and confirm it is a no-op: the dialog was reclaimed by B
            // (a DIFFERENT owner) before that turn arrived, so the frame must stay up.
            QApplication::processEvents();
            UISE_TEST_CHECK(dialog->isVisible());
            UISE_TEST_CHECK(editorB->isEmojiGalleryOpen());
            UISE_TEST_CHECK(editorB->isEmojiGalleryPinned());
        }
    );
}

//! Part of the releaseEmojiGallery() robustness fix: the deferred close is anchored on the
//! window-parented EmojiGallerySharedState, not on the (about to die) editor itself, so an editor
//! destroyed between hide() and the next event-loop turn does not cancel its own pending close
//! and strand the shared dialog floating open with no owner left to ever close it again.
BOOST_AUTO_TEST_CASE(TestEmojiGalleryClosesWhenOwningEditorDestroyedWhileHiding)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            QWidget window;
            auto* layout=Layout::vertical(&window);
            auto* editor=new MessageEditor(&window);
            layout->addWidget(editor);
            editor->setEmojiButtonVisible(true);
            window.show();

            editor->openEmojiGallery();
            UISE_TEST_CHECK(editor->isEmojiGalleryPinned());

            auto* dialog=window.findChild<FloatingEmojiGalleryDialog*>();
            UISE_TEST_REQUIRE(dialog!=nullptr);
            UISE_TEST_CHECK(dialog->isVisible());

            // hide() schedules the deferred close; destroying the editor right after (before
            // that turn runs) must not cancel it -- the dialog is parented to the WINDOW, not to
            // the editor.
            editor->hide();
            delete editor;
            editor=nullptr;

            QApplication::processEvents();
            UISE_TEST_CHECK(!dialog->isVisible());
        }
    );
}

BOOST_AUTO_TEST_CASE(TestEmojiGalleryFitsWholeDefaultPack)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            // The size request: the dialog's grid must hold the WHOLE default pack with no
            // scrolling. 9 columns x 6 visible rows = 54 slots for 50 icons, and ceil(50/9) is
            // exactly 6 -- so this asserts the arithmetic the QSS depends on, and fails loudly if
            // the pack ever outgrows the grid it is displayed in.
            auto pack=ReactionIconPacks::instance().defaultPack();
            UISE_TEST_CHECK(pack!=nullptr);

            const int columns=9;
            const int visibleRows=6;
            const auto needed=(pack->count()+columns-1)/columns;
            UISE_TEST_CHECK(needed<=static_cast<size_t>(visibleRows));
        }
    );
}

BOOST_AUTO_TEST_CASE(TestMarkdownExportDoesNotHardWrapLongLines)
{
    TestThread::instance()->execGuiThread(
        [&]()
        {
            // Qt's own toMarkdown() breaks prose at 80 columns, and in a chat those breaks are
            // indistinguishable from line breaks the user typed: a long pasted paragraph came out as
            // a ragged stack of short lines, and a wrap next to an emphasis marker wrote the marker
            // before the newline. Every newline in the export must be one the user typed.
            QString word(QStringLiteral("lorem"));
            QStringList words;
            for (int i=0;i<60;++i)
            {
                words.append(word);
            }
            const auto longLine=words.join(QLatin1Char(' '));

            MessageEditor editor;
            editor.setMessageEditingMode(MessageEditingMode::Wysiwyg);
            editor.loadText(longLine+QStringLiteral("\nsecond line"),TextFormat::Markdown);

            const auto md=editor.text(TextFormat::Markdown);
            UISE_TEST_CHECK_EQUAL(md.trimmed().count(QLatin1Char('\n')),1);
            UISE_TEST_CHECK(md.startsWith(longLine));
        }
    );
}

BOOST_AUTO_TEST_SUITE_END()
