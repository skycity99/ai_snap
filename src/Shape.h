#pragma once

#include <windows.h>
#include <gdiplus.h>
#include <vector>
#include <string>

using namespace Gdiplus;

enum ToolType {
    TOOL_NONE,
    TOOL_RECT,
    TOOL_CIRCLE,
    TOOL_PEN,
    TOOL_ARROW,
    TOOL_TEXT
};

struct Shape {
    virtual ~Shape() {}
    virtual void Draw(Graphics& graphics) = 0;
    
    // HitTest and Move for dragging
    virtual bool Contains(int x, int y) { return false; }
    virtual void Move(int dx, int dy) {}

    Color color = Color(255, 255, 0, 0); 
    float width = 3.0f;
    DashStyle style = DashStyleSolid;
};

struct ShapeRect : public Shape {
    Rect rect;
    void Draw(Graphics& graphics) override {
        Pen pen(color, width);
        pen.SetDashStyle(style);
        graphics.DrawRectangle(&pen, rect);
    }
    bool Contains(int x, int y) override {
        return rect.Contains(x, y);
    }
    void Move(int dx, int dy) override {
        rect.X += dx;
        rect.Y += dy;
    }
};

struct ShapeCircle : public Shape {
    Rect rect;
    void Draw(Graphics& graphics) override {
        Pen pen(color, width);
        pen.SetDashStyle(style);
        graphics.DrawEllipse(&pen, rect);
    }
    bool Contains(int x, int y) override {
        return rect.Contains(x, y);
    }
     void Move(int dx, int dy) override {
        rect.X += dx;
        rect.Y += dy;
    }
};

struct ShapePen : public Shape {
    std::vector<Point> points;
    // Bounding Box for dragging
    Rect GetBounds() {
        if (points.empty()) return Rect(0,0,0,0);
        int minX=points[0].X, minY=points[0].Y, maxX=minX, maxY=minY;
        for(auto& p : points) {
            if(p.X < minX) minX = p.X;
            if(p.Y < minY) minY = p.Y;
            if(p.X > maxX) maxX = p.X;
            if(p.Y > maxY) maxY = p.Y;
        }
        return Rect(minX, minY, maxX - minX, maxY - minY);
    }
    
    void Draw(Graphics& graphics) override {
        if (points.size() < 2) return;
        Pen pen(color, width);
        pen.SetDashStyle(style);
        pen.SetStartCap(LineCapRound);
        pen.SetEndCap(LineCapRound);
        pen.SetLineJoin(LineJoinRound);
        graphics.DrawLines(&pen, points.data(), (INT)points.size());
    }
     bool Contains(int x, int y) override {
        return GetBounds().Contains(x, y);
    }
     void Move(int dx, int dy) override {
        for(auto& p : points) { p.X += dx; p.Y += dy; }
    }
};

struct ShapeArrow : public Shape {
    Point start;
    Point end;
    void Draw(Graphics& graphics) override {
        Pen pen(color, width);
        pen.SetDashStyle(style);
        AdjustableArrowCap arrowCap(width * 2 + 2, width * 2 + 2, true);
        pen.SetCustomEndCap(&arrowCap);
        graphics.DrawLine(&pen, start, end);
    }
    bool Contains(int x, int y) override {
        // Simple bounding box for arrow
        int l = (std::min)(start.X, end.X) - 5;
        int t = (std::min)(start.Y, end.Y) - 5;
        int r = (std::max)(start.X, end.X) + 5;
        int b = (std::max)(start.Y, end.Y) + 5;
        return Rect(l, t, r - l, b - t).Contains(x, y);
    }
    void Move(int dx, int dy) override {
        start.X += dx;
        start.Y += dy;
        end.X += dx;
        end.Y += dy;
    }
};

struct ShapeText : public Shape {
    std::wstring text;
    Rect rect; // Position and Bounding Box
    int fontSize = 24; // Medium default
    int bgFill = 0; // 0: Transparent, 1: Semi-White, 2: Semi-Black
    Color textColor = Color(255, 0, 0, 0); // Default Black text
    
    void Draw(Graphics& graphics) override {
        // Draw Background
        if (bgFill == 1) {
             SolidBrush bg(Color(128, 255, 255, 255));
             graphics.FillRectangle(&bg, rect);
        } else if (bgFill == 2) {
             SolidBrush bg(Color(128, 0, 0, 0));
             graphics.FillRectangle(&bg, rect);
        }

        // Draw Border (using style/color/width from base)
        if (style != DashStyleCustom) { 
             Pen pen(color, width);
             pen.SetDashStyle(style);
             graphics.DrawRectangle(&pen, rect);
        }

        // Draw Text
        FontFamily fontFamily(L"Segoe UI");
        Font font(&fontFamily, (REAL)fontSize, FontStyleBold, UnitPoint);
        SolidBrush textBrush(textColor);
        StringFormat format;
        format.SetAlignment(StringAlignmentCenter);
        format.SetLineAlignment(StringAlignmentCenter);
        
        graphics.DrawString(text.c_str(), -1, &font, RectF((REAL)rect.X, (REAL)rect.Y, (REAL)rect.Width, (REAL)rect.Height), &format, &textBrush);
    }
    bool Contains(int x, int y) override {
        return rect.Contains(x, y);
    }
    void Move(int dx, int dy) override {
        rect.X += dx;
        rect.Y += dy;
    }
};
