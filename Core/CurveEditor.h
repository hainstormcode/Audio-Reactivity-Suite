#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "ColourGrade.h"
#include "LyricLookAndFeel.h"

// The Colour grade's curves, as a graph (the Design panel's Colour grade
// page, in every product): the master curve or the red, green or blue one,
// with its points to drag up and down. A point is one of the look's curve
// controls (the sliders under the graph show the same values; a double-click
// puts a point back on the line). Input runs left to right, output bottom to top.
class CurveEditor final : public juce::Component, public juce::SettableTooltipClient
{
public:
    // The look's value of a control, and a new one for it (as one edit).
    std::function<float(const juce::String& id)> valueOf;
    std::function<void(const juce::String& id, float value)> setValue;
    // A drag starts and ends (one undo step for the whole drag).
    std::function<void(const juce::String& id)> onDragStart, onDragEnd;

    CurveEditor()
    {
        setTitle("Colour curves");
        setTooltip("The colour curves: pick Master, Red, Green or Blue, then drag a point up or down. Double-click a point to put it back.");
    }

    int getChannel() const { return channel; } // 0 master, 1 red, 2 green, 3 blue.
    void setChannel(int newChannel)
    {
        channel = juce::jlimit(0, 3, newChannel);
        repaint();
    }

    // The controls of the shown curve's points, left to right.
    juce::StringArray pointIds() const
    {
        switch (channel)
        {
            case 1: return { "curve_red_shadows", "curve_red_mids", "curve_red_highlights" };
            case 2: return { "curve_green_shadows", "curve_green_mids", "curve_green_highlights" };
            case 3: return { "curve_blue_shadows", "curve_blue_mids", "curve_blue_highlights" };
            default: return { "curve_black", "curve_shadows", "curve_mids", "curve_highlights", "curve_white" };
        }
    }
    // Where a point is along the curve (its input).
    float pointInput(int index) const { return channel == 0 ? (float)index * 0.25f : (float)(index + 1) * 0.25f; }

    juce::Rectangle<float> graphArea() const
    {
        return getLocalBounds().toFloat().withTrimmedTop(26.0f).reduced(7.0f, 5.0f);
    }
    juce::Rectangle<float> tabArea(int index) const
    {
        const float width = (float)getWidth() / 4.0f;
        return { width * (float)index, 0.0f, width, 22.0f };
    }
    juce::Point<float> pointPosition(int index) const
    {
        const auto graph = graphArea();
        const auto ids = pointIds();
        const float input = pointInput(index);
        const float output = juce::jlimit(0.0f, 1.0f, input + read(ids[index]) * ColourGrade::curveReach);
        return { graph.getX() + input * graph.getWidth(), graph.getBottom() - output * graph.getHeight() };
    }

    void paint(juce::Graphics& g) override
    {
        static const char* names[] { "Master", "Red", "Green", "Blue" };
        static const juce::Colour colours[] { juce::Colour(0xffe8e8ee), juce::Colour(0xffff6b6b), juce::Colour(0xff5fd38d), juce::Colour(0xff6ba8ff) };
        for (int i = 0; i < 4; ++i)
        {
            const auto tab = tabArea(i).reduced(2.0f, 1.0f);
            g.setColour(i == channel ? LyricTheme::elevated : LyricTheme::raised);
            g.fillRoundedRectangle(tab, 5.0f);
            g.setColour(i == channel ? colours[i] : LyricTheme::muted);
            g.setFont(LyricTheme::ui(11.0f, i == channel));
            g.drawText(names[i], tab, juce::Justification::centred);
        }
        const auto graph = graphArea();
        g.setColour(LyricTheme::canvas);
        g.fillRoundedRectangle(graph.expanded(4.0f), 6.0f);
        g.setColour(LyricTheme::borderSoft);
        g.drawRoundedRectangle(graph.expanded(4.0f).reduced(0.5f), 6.0f, 1.0f);
        for (int i = 1; i < 4; ++i)
        {
            const float part = (float)i * 0.25f;
            g.drawVerticalLine(juce::roundToInt(graph.getX() + part * graph.getWidth()), graph.getY(), graph.getBottom());
            g.drawHorizontalLine(juce::roundToInt(graph.getY() + part * graph.getHeight()), graph.getX(), graph.getRight());
        }
        // The straight line (no change), then the curve.
        g.setColour(LyricTheme::subtle.withAlpha(0.5f));
        g.drawLine(graph.getX(), graph.getBottom(), graph.getRight(), graph.getY(), 1.0f);
        const auto heights = shownCurve();
        juce::Path curve;
        const int steps = juce::jmax(16, (int)graph.getWidth() / 2);
        for (int i = 0; i <= steps; ++i)
        {
            const float input = (float)i / (float)steps;
            const float output = juce::jlimit(0.0f, 1.0f, ColourGrade::curveAt(heights, input));
            const juce::Point<float> at(graph.getX() + input * graph.getWidth(), graph.getBottom() - output * graph.getHeight());
            if (i == 0) curve.startNewSubPath(at);
            else curve.lineTo(at);
        }
        g.setColour(colours[channel]);
        g.strokePath(curve, juce::PathStrokeType(1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        const int count = pointIds().size();
        for (int i = 0; i < count; ++i)
        {
            const auto at = pointPosition(i);
            g.setColour(LyricTheme::canvas);
            g.fillEllipse(juce::Rectangle<float>(11.0f, 11.0f).withCentre(at));
            g.setColour(colours[channel]);
            if (i == dragged || i == hovered) g.fillEllipse(juce::Rectangle<float>(9.0f, 9.0f).withCentre(at));
            else g.drawEllipse(juce::Rectangle<float>(8.0f, 8.0f).withCentre(at), 1.6f);
        }
    }

    void mouseMove(const juce::MouseEvent& e) override
    {
        const int over = pointAt(e.position);
        if (over != hovered)
        {
            hovered = over;
            repaint();
        }
    }
    void mouseExit(const juce::MouseEvent&) override
    {
        hovered = -1;
        repaint();
    }
    void mouseDown(const juce::MouseEvent& e) override
    {
        for (int i = 0; i < 4; ++i)
            if (tabArea(i).contains(e.position))
            {
                setChannel(i);
                return;
            }
        dragged = pointAt(e.position);
        if (dragged >= 0 && onDragStart) onDragStart(pointIds()[dragged]);
        repaint();
    }
    void mouseDrag(const juce::MouseEvent& e) override
    {
        if (dragged < 0) return;
        const auto graph = graphArea();
        const float output = (graph.getBottom() - e.position.y) / juce::jmax(1.0f, graph.getHeight());
        write(pointIds()[dragged], juce::jlimit(-1.0f, 1.0f, (output - pointInput(dragged)) / ColourGrade::curveReach));
        repaint();
    }
    void mouseUp(const juce::MouseEvent&) override
    {
        if (dragged >= 0 && onDragEnd) onDragEnd(pointIds()[dragged]);
        dragged = -1;
        repaint();
    }
    void mouseDoubleClick(const juce::MouseEvent& e) override
    {
        if (const int point = pointAt(e.position); point >= 0)
        {
            write(pointIds()[point], 0.0f);
            repaint();
        }
    }

private:
    int channel = 0, dragged = -1, hovered = -1;

    float read(const juce::String& id) const { return valueOf ? valueOf(id) : 0.0f; }
    void write(const juce::String& id, float value) { if (setValue) setValue(id, value); }
    int pointAt(juce::Point<float> position) const
    {
        const int count = pointIds().size();
        int nearest = -1;
        float best = 14.0f;
        for (int i = 0; i < count; ++i)
            if (const float distance = pointPosition(i).getDistanceFrom(position); distance < best)
            {
                best = distance;
                nearest = i;
            }
        return nearest;
    }
    // The shown curve's five heights.
    std::array<float, ColourGrade::masterPoints> shownCurve() const
    {
        CreativeEffects e;
        e.curveBlack = read("curve_black"); e.curveShadows = read("curve_shadows"); e.curveMids = read("curve_mids");
        e.curveHighlights = read("curve_highlights"); e.curveWhite = read("curve_white");
        e.curveRedShadows = read("curve_red_shadows"); e.curveRedMids = read("curve_red_mids"); e.curveRedHighlights = read("curve_red_highlights");
        e.curveGreenShadows = read("curve_green_shadows"); e.curveGreenMids = read("curve_green_mids"); e.curveGreenHighlights = read("curve_green_highlights");
        e.curveBlueShadows = read("curve_blue_shadows"); e.curveBlueMids = read("curve_blue_mids"); e.curveBlueHighlights = read("curve_blue_highlights");
        return channel == 0 ? ColourGrade::masterCurve(e) : ColourGrade::channelCurve(e, channel - 1);
    }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(CurveEditor)
};
