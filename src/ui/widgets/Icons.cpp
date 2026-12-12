#include "ui/widgets/Icons.h"

namespace take::ui
{
IconShape iconShape (Icon icon)
{
    IconShape s;
    auto& p = s.stroke;
    auto& f = s.fill;

    switch (icon)
    {
        case Icon::Play:
            f.addTriangle (8.5f, 6.0f, 8.5f, 18.0f, 18.5f, 12.0f);
            break;

        case Icon::Stop:
            f.addRoundedRectangle (7.0f, 7.0f, 10.0f, 10.0f, 1.8f);
            break;

        case Icon::Return:
            f.addRoundedRectangle (5.5f, 6.5f, 2.2f, 11.0f, 1.0f);
            f.addTriangle (18.5f, 6.5f, 18.5f, 17.5f, 9.5f, 12.0f);
            break;

        case Icon::Record:
            f.addEllipse (6.5f, 6.5f, 11.0f, 11.0f);
            break;

        case Icon::Cycle:
            p.startNewSubPath (6.0f, 13.5f);
            p.lineTo (6.0f, 11.0f);
            p.quadraticTo (6.0f, 8.0f, 9.0f, 8.0f);
            p.lineTo (17.0f, 8.0f);
            p.startNewSubPath (18.0f, 10.5f);
            p.lineTo (18.0f, 13.0f);
            p.quadraticTo (18.0f, 16.0f, 15.0f, 16.0f);
            p.lineTo (7.0f, 16.0f);
            f.addTriangle (15.0f, 5.0f, 19.0f, 8.0f, 15.0f, 11.0f);
            f.addTriangle (9.0f, 13.0f, 5.0f, 16.0f, 9.0f, 19.0f);
            break;

        case Icon::Metronome:
            p.startNewSubPath (8.0f, 19.0f);
            p.lineTo (10.5f, 5.0f);
            p.lineTo (13.5f, 5.0f);
            p.lineTo (16.0f, 19.0f);
            p.closeSubPath();
            p.startNewSubPath (12.0f, 15.0f);
            p.lineTo (17.5f, 7.5f);
            break;

        case Icon::Undo:
            p.startNewSubPath (9.0f, 8.5f);
            p.lineTo (14.0f, 8.5f);
            p.quadraticTo (18.5f, 8.5f, 18.5f, 13.0f);
            p.quadraticTo (18.5f, 17.5f, 14.0f, 17.5f);
            p.lineTo (9.0f, 17.5f);
            f.addTriangle (10.0f, 5.0f, 5.5f, 8.5f, 10.0f, 12.0f);
            break;

        case Icon::Redo:
            p.startNewSubPath (15.0f, 8.5f);
            p.lineTo (10.0f, 8.5f);
            p.quadraticTo (5.5f, 8.5f, 5.5f, 13.0f);
            p.quadraticTo (5.5f, 17.5f, 10.0f, 17.5f);
            p.lineTo (15.0f, 17.5f);
            f.addTriangle (14.0f, 5.0f, 18.5f, 8.5f, 14.0f, 12.0f);
            break;

        case Icon::Search:
            p.addEllipse (5.5f, 5.5f, 10.0f, 10.0f);
            p.startNewSubPath (14.0f, 14.0f);
            p.lineTo (18.5f, 18.5f);
            break;

        case Icon::Menu:
            for (float y : { 7.5f, 12.0f, 16.5f })
            {
                p.startNewSubPath (5.5f, y);
                p.lineTo (18.5f, y);
            }
            break;

        case Icon::ChevronDown:
            p.startNewSubPath (8.0f, 10.0f);
            p.lineTo (12.0f, 14.0f);
            p.lineTo (16.0f, 10.0f);
            break;

        case Icon::Lock:
            f.addRoundedRectangle (6.5f, 11.0f, 11.0f, 8.0f, 1.8f);
            p.startNewSubPath (9.0f, 11.0f);
            p.lineTo (9.0f, 8.5f);
            p.quadraticTo (9.0f, 5.5f, 12.0f, 5.5f);
            p.quadraticTo (15.0f, 5.5f, 15.0f, 8.5f);
            p.lineTo (15.0f, 11.0f);
            break;

        case Icon::Pointer:
            f.startNewSubPath (7.0f, 4.5f);
            f.lineTo (17.5f, 14.0f);
            f.lineTo (12.8f, 14.5f);
            f.lineTo (15.2f, 19.0f);
            f.lineTo (13.0f, 20.0f);
            f.lineTo (10.7f, 15.4f);
            f.lineTo (7.0f, 18.5f);
            f.closeSubPath();
            break;

        case Icon::Scissors:
            p.addEllipse (5.0f, 14.0f, 5.0f, 5.0f);
            p.addEllipse (14.0f, 14.0f, 5.0f, 5.0f);
            p.startNewSubPath (9.0f, 14.5f);
            p.lineTo (16.5f, 4.5f);
            p.startNewSubPath (15.0f, 14.5f);
            p.lineTo (7.5f, 4.5f);
            break;

        case Icon::Pencil:
            p.startNewSubPath (6.0f, 18.0f);
            p.lineTo (7.0f, 14.5f);
            p.lineTo (15.5f, 6.0f);
            p.lineTo (18.0f, 8.5f);
            p.lineTo (9.5f, 17.0f);
            p.closeSubPath();
            break;

        case Icon::Plus:
            p.startNewSubPath (12.0f, 6.0f);
            p.lineTo (12.0f, 18.0f);
            p.startNewSubPath (6.0f, 12.0f);
            p.lineTo (18.0f, 12.0f);
            break;

        case Icon::Collapsed:
            f.addTriangle (9.5f, 7.0f, 9.5f, 17.0f, 16.0f, 12.0f);
            break;

        case Icon::Expanded:
            f.addTriangle (7.0f, 9.5f, 17.0f, 9.5f, 12.0f, 16.0f);
            break;

        case Icon::Close:
            p.startNewSubPath (7.5f, 7.5f);
            p.lineTo (16.5f, 16.5f);
            p.startNewSubPath (16.5f, 7.5f);
            p.lineTo (7.5f, 16.5f);
            break;

        case Icon::Speaker:
            f.startNewSubPath (5.0f, 10.0f);
            f.lineTo (8.5f, 10.0f);
            f.lineTo (13.0f, 6.0f);
            f.lineTo (13.0f, 18.0f);
            f.lineTo (8.5f, 14.0f);
            f.lineTo (5.0f, 14.0f);
            f.closeSubPath();
            p.startNewSubPath (16.0f, 9.0f);
            p.quadraticTo (18.0f, 12.0f, 16.0f, 15.0f);
            break;
    }
    return s;
}

void drawIcon (juce::Graphics& g, Icon icon, juce::Rectangle<float> area, juce::Colour colour, float strokeWidth)
{
    const auto shape = iconShape (icon);
    const float side = juce::jmin (area.getWidth(), area.getHeight());
    const auto box = juce::Rectangle<float> (side, side).withCentre (area.getCentre());
    const auto transform = juce::AffineTransform::scale (side / 24.0f).translated (box.getX(), box.getY());

    g.setColour (colour);
    if (! shape.fill.isEmpty())
        g.fillPath (shape.fill, transform);
    if (! shape.stroke.isEmpty())
        // The transform scales the stroke too, so give the width in grid units.
        g.strokePath (shape.stroke,
                      juce::PathStrokeType (strokeWidth * 24.0f / side, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                      transform);
}
} // namespace take::ui
