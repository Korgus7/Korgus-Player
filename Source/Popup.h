#pragma once
#include "Common.h"

// Spoločný vzhľad a rozloženie vyskakovacích okien (AlertWindow aj vlastné okná).
namespace kp
{
constexpr int kcPopupM = 16;       // okraj vlastných okien na tieň
constexpr int kcHeadH = 34;        // pás s nadpisom

inline Colour kcPopupBg()     { return col::light ? Colour (0xfff6f8fb) : Colour (0xff222a35); }
inline Colour kcPopupHead()   { return col::light ? Colour (0xffe3e9f1) : Colour (0xff2a3442); }
inline Colour kcFieldLine()   { return col::light ? Colour (0xff9aa6b5) : Colour (0xff55647a); }
inline Colour kcFieldFocus()  { return col::light ? Colour (0xff2f6fc4) : Colour (0xff6d9fe0); }

// podklad karty: pozadie, pás s nadpisom, tenký rámik
inline void kcPaintCard (Graphics& g, juce::Rectangle<int> card, int headH = kcHeadH)
{
    g.setColour (kcPopupBg());
    g.fillRect (card);
    g.setColour (kcPopupHead());
    g.fillRect (card.withHeight (headH));
    g.setColour (col::line);
    g.fillRect (card.withTop (card.getY() + headH - 1).withHeight (1));
    g.drawRect (card, 1);
}

// spoločný podklad vyskakovacieho okna s tieňom (komponent má okraj kcPopupM na tieň)
inline void kcPaintPopup (Graphics& g, juce::Rectangle<int> card)
{
    DropShadow (Colours::black.withAlpha (col::light ? 0.22f : 0.5f), 14, { 0, 4 }).drawForRectangle (g, card);
    kcPaintCard (g, card);
}

// text pod nadpisom (AlertWindow ho inak nevydá; popis má tvar „nadpis. text“)
inline String kcAlertText (AlertWindow& w)
{
    return w.getDescription().substring (w.getName().length() + 2).trim();
}

inline TextLayout kcAlertTextLayout (AlertWindow& w, int width)
{
    AttributedString a;
    a.setJustification (w.containsAnyExtraComponents() ? Justification::topLeft : Justification::centredTop);
    a.append (kcAlertText (w), FontOptions (13.0f), col::text);
    TextLayout t;
    t.createLayout (a, (float) width);
    return t;
}

constexpr int kcAlertPad = 18, kcAlertTop = kcHeadH + 14;

// Rozloženie AlertWindow: malé okno, text, políčka s rámikom, tlačidlá v strede.
// Klávesnica patrí najprv políčkam a až potom tlačidlám (JUCE to má naopak – preto sa nedalo hneď písať).
// Volať po pridaní všetkých prvkov a po setMessage. firstLabel = či má prvé políčko vlastný popis.
inline void kcLayoutAlert (AlertWindow& w, int minWidth = 340, bool firstLabel = true)
{
    const int gap = 8, buttonH = 27, fieldH = 28;
    std::vector<Component*> fields;
    for (auto* c : w.getChildren())
    {
        bool custom = false;
        for (int i = 0; i < w.getNumCustomComponents(); ++i) custom = custom || w.getCustomComponent (i) == c;
        if (custom || dynamic_cast<TextEditor*> (c) != nullptr || dynamic_cast<ComboBox*> (c) != nullptr || dynamic_cast<ProgressBar*> (c) != nullptr)
            fields.push_back (c);
    }

    int buttonsW = -gap;
    for (int i = 0; i < w.getNumButtons(); ++i) buttonsW += w.getButton (i)->getWidth() + gap;

    const int maxWidth = jmax (minWidth, 440);
    int width = jmax (minWidth, buttonsW + 2 * kcAlertPad,
                      GlyphArrangement::getStringWidthInt (FontOptions (14.0f), w.getName()) + 2 * kcAlertPad);
    for (auto& line : StringArray::fromLines (kcAlertText (w)))
        width = jmax (width, jmin (maxWidth, GlyphArrangement::getStringWidthInt (FontOptions (13.0f), line) + 2 * kcAlertPad + 6));
    for (auto* c : fields)
        if (dynamic_cast<TextEditor*> (c) == nullptr && dynamic_cast<ComboBox*> (c) == nullptr && dynamic_cast<ProgressBar*> (c) == nullptr)
            width = jmax (width, c->getWidth() + 2 * kcAlertPad);
    if (auto* p = w.getParentComponent()) width = jmin (width, p->getWidth() - 24);

    const int inner = width - 2 * kcAlertPad;
    int y = kcAlertTop;
    const bool hasText = kcAlertText (w).isNotEmpty();
    if (hasText) y += (int) std::ceil (kcAlertTextLayout (w, inner).getHeight());

    std::vector<std::pair<Component*, juce::Rectangle<int>>> places;
    int order = 1;
    for (size_t i = 0; i < fields.size(); ++i)
    {
        auto* c = fields[i];
        const bool field = dynamic_cast<TextEditor*> (c) != nullptr || dynamic_cast<ComboBox*> (c) != nullptr;
        const bool label = field ? (i > 0 || firstLabel) : (dynamic_cast<ProgressBar*> (c) == nullptr && c->getName().isNotEmpty());
        if (i > 0 || hasText) y += i > 0 ? 10 : 7;
        if (label) y += 17;
        const int h = field ? fieldH : (dynamic_cast<ProgressBar*> (c) != nullptr ? 18 : c->getHeight());
        places.push_back ({ c, { kcAlertPad, y, inner, h } });
        y += h;
        c->setExplicitFocusOrder (order++);
        if (auto* ed = dynamic_cast<TextEditor*> (c); ed != nullptr && ! ed->isMultiLine())
        {
            ed->applyFontToAllText (FontOptions (14.0f));
            ed->setIndents (8, 0);
            ed->setJustification (Justification::centredLeft);
        }
    }
    y += 16;
    const int buttonY = y;
    y += buttonH + 14;

    const auto centre = w.getParentComponent() != nullptr ? w.getParentComponent()->getLocalBounds().getCentre() : w.getBounds().getCentre();
    w.setBounds (juce::Rectangle<int> (width, y).withCentre (centre));
    for (auto& [c, r] : places) c->setBounds (r);
    int x = (width - buttonsW) / 2;
    for (int i = 0; i < w.getNumButtons(); ++i)
    {
        auto* b = w.getButton (i);
        b->setBounds (x, buttonY, b->getWidth(), buttonH);
        b->setExplicitFocusOrder (order++);
        x += b->getWidth() + gap;
    }
    w.repaint();
}

// klávesnicu do prvého políčka (alebo na hlavné tlačidlo, keď okno políčko nemá)
inline void kcFocusAlert (AlertWindow& w)
{
    for (auto* c : w.getChildren())
        if (auto* ed = dynamic_cast<TextEditor*> (c); ed != nullptr && ! ed->isReadOnly()) { ed->grabKeyboardFocus(); return; }
    w.grabKeyboardFocus();
}
}
