/* Draw and input share these bounds. Keep navigation in its artwork overlay,
   rather than stretching retail FIB coordinates over the whole display. */
static rectangle muiFrontendPanel(bool32 right)
{
    sdword width = MIN2(MAIN_WindowWidth * 44 / 100,
        MAX2(MAIN_WindowWidth * 32 / 100, uiScaleSize(370)));
    return muiRect(right ? MAIN_WindowWidth - width : 0, 0,
                   right ? MAIN_WindowWidth : width, MAIN_WindowHeight);
}

static rectangle muiFrontendItem(bool32 right, sdword index, sdword count)
{
    rectangle panel = muiFrontendPanel(right);
    sdword pad = MIN2(uiScaleSize(28), (panel.x1 - panel.x0) / 12);
    sdword top = MIN2(uiScaleSize(166), MAIN_WindowHeight / 4);
    sdword gap = MAX2(4, uiScaleSize(8));
    sdword height = MIN2(uiScaleSize(62),
        (MAIN_WindowHeight - top - uiScaleSize(80) - (count - 1) * gap) / count);
    return muiRect(panel.x0 + pad, top + index * (height + gap),
        panel.x1 - pad, top + index * (height + gap) + height);
}

enum { MUI_MAIN_ITEM_COUNT = 8 };

typedef struct MuiCenteredMainLayout {
    rectangle panel, heading, firstRow, theme, emblem;
    sdword rowStep, drawerStep;
} MuiCenteredMainLayout;

static void muiBuildCenteredMainLayout(MuiCenteredMainLayout *out)
{
    sdword w = MAIN_WindowWidth, h = MAIN_WindowHeight;
    sdword padding = MIN2(uiScaleSize(24), w / 16);
    sdword width = MIN2(w - 2 * padding,
        MAX2(uiScaleSize(220), MIN2(w / 4, uiScaleSize(390))));
    sdword left = (w - width) / 2, right = left + width;
    sdword headingHeight = MIN2(uiScaleSize(110), h / 6);
    sdword themeWidth = MIN2(uiScaleSize(150), width);
    sdword themeHeight = MIN2(uiScaleSize(32), h / 12);
    sdword themeGap = MIN2(uiScaleSize(16), h / 30);
    sdword rowGap, rowsHeight, top, themeTop, emblemSize;
    sdword emblemTop = h * 15 / 1000;

    out->rowStep = MAX2(1, MIN2(uiScaleSize(48), h / 20));
    rowGap = MIN2(uiScaleSize(6), out->rowStep / 6);
    rowsHeight = MUI_MAIN_ITEM_COUNT * out->rowStep - rowGap;
    top = (h - headingHeight - rowsHeight - themeGap - themeHeight) / 2;
    themeTop = top + headingHeight + rowsHeight + themeGap;
    /* The resting controls stay centered. Reserve room below for the
       larger of the two mutually exclusive drawers without moving its trigger. */
    out->drawerStep = MAX2(1, MIN2(uiScaleSize(38),
        (top - MIN2(uiScaleSize(12), h / 32)) / 4));
    out->panel = muiRect(left - padding, 0, right + padding, h);
    out->heading = muiRect(left, top, right, top + headingHeight);
    emblemSize = MAX2(0, MIN2(MIN2(uiScaleSize(144), h * 15 / 100),
                             MIN2(width, top - 2 * emblemTop)));
    out->emblem = muiRect((w - emblemSize) / 2, emblemTop,
        (w - emblemSize) / 2 + emblemSize, emblemTop + emblemSize);
    out->firstRow = muiRect(left, out->heading.y1, right,
        out->heading.y1 + out->rowStep - rowGap);
    out->theme = muiRect((w - themeWidth) / 2, themeTop,
        (w - themeWidth) / 2 + themeWidth, themeTop + themeHeight);
}

static rectangle muiCenteredMainDrawerItem(rectangle parent, sdword step,
                                           sdword index, real32 expansion)
{
    sdword inset = MIN2(uiScaleSize(24), (parent.x1 - parent.x0) / 12);
    sdword gap = MIN2(uiScaleSize(6), step / 5);
    sdword top = parent.y1 + (sdword)((gap + index * step) * expansion + 0.5f);
    sdword height = MAX2(1, (sdword)((step - gap) * expansion + 0.5f));
    return muiRect(parent.x0 + inset, top, parent.x1 - inset, top + height);
}

typedef struct MuiStoryLayout {
    rectangle panel, preview, races[2], colors, thrust, start, load, back;
} MuiStoryLayout;

static void muiBuildStoryLayout(MuiStoryLayout *out)
{
    sdword w = MIN2(MAIN_WindowWidth - uiScaleSize(48), uiScaleSize(1000));
    sdword h = MIN2(MAIN_WindowHeight - uiScaleSize(48), uiScaleSize(614));
    sdword x = (MAIN_WindowWidth - w) / 2, y = (MAIN_WindowHeight - h) / 2;
    sdword p = MIN2(uiScaleSize(24), w / 32), gap = uiScaleSize(12);
    sdword foot = y + h - uiScaleSize(64), left = x + p;
    sdword side = MIN2(w / 3, uiScaleSize(280));
    sdword right = x + w - p, split = left + side;
    out->panel = muiRect(x, y, x + w, y + h);
    out->races[0] = muiRect(left, y + uiScaleSize(130), split, y + uiScaleSize(174));
    out->races[1] = muiRect(left, y + uiScaleSize(184), split, y + uiScaleSize(228));
    out->colors = muiRect(left, y + uiScaleSize(252), split, y + uiScaleSize(296));
    out->load = muiRect(left, y + uiScaleSize(314), split, y + uiScaleSize(358));
    out->preview = muiRect(split + uiScaleSize(22), y + uiScaleSize(84), right, foot - gap);
    out->thrust = muiRect(out->preview.x0 + gap, out->preview.y1 - uiScaleSize(40),
                          out->preview.x1 - gap, out->preview.y1 - uiScaleSize(8));
    out->back = muiRect(left, foot, left + uiScaleSize(126), foot + uiScaleSize(40));
    out->start = muiRect(right - uiScaleSize(200), foot, right, foot + uiScaleSize(40));
}

/* A compact palette beside a generous model viewport. This is deliberately
   separate from the three-column settings layout. */
static void muiBuildFleetColorLayout(ModernUILayout *out)
{
    sdword pad = uiScaleSize(20), gap = uiScaleSize(14), i;
    sdword rail = MIN2(uiScaleSize(190), MAIN_WindowWidth / 6);
    sdword chart = MIN2(uiScaleSize(360), MAIN_WindowWidth * 30 / 100);
    sdword bottom = MAIN_WindowHeight - pad;
    memset(out, 0, sizeof(*out));
    out->canvas = muiRect(0, 0, MAIN_WindowWidth, MAIN_WindowHeight);
    out->rail = muiRect(pad, pad, pad + rail, bottom);
    out->content = muiRect(out->rail.x1 + gap, pad,
        out->rail.x1 + gap + chart, bottom);
    out->preview = muiRect(out->content.x1 + gap, pad, MAIN_WindowWidth - pad, bottom);
    for (i = 0; i < MUI_COLOR_TAB_COUNT; ++i)
        out->tabs[i] = muiRect(out->rail.x0 + uiScaleSize(8), pad + uiScaleSize(112 + i * 46),
            out->rail.x1 - uiScaleSize(8), pad + uiScaleSize(150 + i * 46));
    out->apply = muiRect(out->content.x1 - uiScaleSize(116), bottom - uiScaleSize(56),
                         out->content.x1 - uiScaleSize(14), bottom - uiScaleSize(18));
    out->cancel = muiRect(out->content.x0 + uiScaleSize(14), out->apply.y0,
                          out->apply.x0 - uiScaleSize(10), out->apply.y1);
}
