"""Generate BlueprintCopilot PDF user manual from README.md."""

import os
from reportlab.lib.pagesizes import A4
from reportlab.lib.styles import getSampleStyleSheet, ParagraphStyle
from reportlab.lib.units import cm
from reportlab.lib import colors
from reportlab.platypus import (
    SimpleDocTemplate, Paragraph, Spacer, HRFlowable,
    Preformatted, KeepTogether
)
from reportlab.lib.enums import TA_LEFT, TA_CENTER

OUTPUT = os.path.join(os.path.dirname(__file__), "BlueprintCopilot_UserManual.pdf")
README = os.path.join(os.path.dirname(__file__), "README.md")

# ── Colour palette ────────────────────────────────────────────────────────────
BLUE_DARK   = colors.HexColor("#1A237E")   # title / h1
BLUE_MID    = colors.HexColor("#283593")   # h2
BLUE_LIGHT  = colors.HexColor("#3949AB")   # h3
RULE_COLOR  = colors.HexColor("#C5CAE9")
CODE_BG     = colors.HexColor("#F5F5F5")
CODE_FG     = colors.HexColor("#212121")
BODY_FG     = colors.HexColor("#212121")
MUTED       = colors.HexColor("#616161")

# ── Styles ────────────────────────────────────────────────────────────────────
ss = getSampleStyleSheet()

def make_style(name, parent="Normal", **kw):
    return ParagraphStyle(name, parent=ss[parent], **kw)

styles = {
    "title": make_style("ManTitle",
        fontSize=26, leading=32, textColor=BLUE_DARK,
        spaceAfter=4, alignment=TA_CENTER, fontName="Helvetica-Bold"),
    "subtitle": make_style("ManSubtitle",
        fontSize=12, leading=16, textColor=MUTED,
        spaceAfter=2, alignment=TA_CENTER),
    "h1": make_style("ManH1",
        fontSize=18, leading=22, textColor=BLUE_DARK,
        spaceBefore=18, spaceAfter=6, fontName="Helvetica-Bold"),
    "h2": make_style("ManH2",
        fontSize=14, leading=18, textColor=BLUE_MID,
        spaceBefore=14, spaceAfter=4, fontName="Helvetica-Bold"),
    "h3": make_style("ManH3",
        fontSize=11, leading=15, textColor=BLUE_LIGHT,
        spaceBefore=10, spaceAfter=3, fontName="Helvetica-Bold"),
    "body": make_style("ManBody",
        fontSize=10, leading=15, textColor=BODY_FG,
        spaceAfter=4),
    "bullet": make_style("ManBullet",
        fontSize=10, leading=15, textColor=BODY_FG,
        leftIndent=12, spaceAfter=2),
    "code": make_style("ManCode",
        fontSize=8.5, leading=13, textColor=CODE_FG,
        fontName="Courier", leftIndent=12, rightIndent=12,
        backColor=CODE_BG, borderPadding=(4, 6, 4, 6)),
    "bold_label": make_style("ManBoldLabel",
        fontSize=10, leading=14, textColor=BODY_FG,
        spaceAfter=2, fontName="Helvetica-Bold"),
}

# ── Helpers ───────────────────────────────────────────────────────────────────

def rule(weight=0.5, color=RULE_COLOR):
    return HRFlowable(width="100%", thickness=weight, color=color,
                      spaceAfter=6, spaceBefore=2)

def inline_format(text: str) -> str:
    """Convert inline markdown (bold, italic, code) to ReportLab XML."""
    import re
    # Escape ampersands first
    text = text.replace("&", "&amp;")
    # Code spans  `…`
    text = re.sub(r"`([^`]+)`",
                  r'<font name="Courier" color="#C62828">\1</font>', text)
    # Bold  **…**
    text = re.sub(r"\*\*(.+?)\*\*", r"<b>\1</b>", text)
    # Italic  *…*
    text = re.sub(r"\*(.+?)\*", r"<i>\1</i>", text)
    return text

def parse_readme(path: str):
    """Parse README.md and return a list of ReportLab flowables."""
    with open(path, encoding="utf-8") as fh:
        lines = fh.readlines()

    story = []
    i = 0
    in_code = False
    code_buf = []
    bullet_buf = []

    def flush_bullets():
        nonlocal bullet_buf
        if not bullet_buf:
            return
        for b in bullet_buf:
            story.append(Paragraph(
                f"\u2022\u00a0\u00a0{inline_format(b)}", styles["bullet"]
            ))
        story.append(Spacer(1, 4))
        bullet_buf = []

    def flush_code():
        nonlocal code_buf
        if not code_buf:
            return
        text = "\n".join(code_buf)
        story.append(Spacer(1, 4))
        story.append(Preformatted(text, styles["code"]))
        story.append(Spacer(1, 6))
        code_buf = []

    title_done = False

    while i < len(lines):
        raw = lines[i].rstrip("\n")
        stripped = raw.strip()

        # Code fence
        if stripped.startswith("```"):
            if in_code:
                flush_code()
                in_code = False
            else:
                flush_bullets()
                in_code = True
            i += 1
            continue

        if in_code:
            code_buf.append(raw)
            i += 1
            continue

        # Headings
        if stripped.startswith("# ") and not title_done:
            flush_bullets()
            title_done = True
            story.append(Spacer(1, 0.6 * cm))
            story.append(Paragraph(stripped[2:], styles["title"]))
            story.append(Spacer(1, 0.15 * cm))
            i += 1
            continue

        if stripped.startswith("**Created by"):
            flush_bullets()
            text = stripped.strip("*")
            story.append(Paragraph(text, styles["subtitle"]))
            i += 1
            continue

        if stripped.startswith("Unreal Engine"):
            flush_bullets()
            story.append(Paragraph(stripped, styles["subtitle"]))
            story.append(Spacer(1, 0.3 * cm))
            story.append(rule(weight=1.5, color=BLUE_DARK))
            i += 1
            continue

        if stripped.startswith("## "):
            flush_bullets()
            story.append(rule())
            story.append(Paragraph(stripped[3:], styles["h1"]))
            i += 1
            continue

        if stripped.startswith("### "):
            flush_bullets()
            story.append(Paragraph(stripped[4:], styles["h2"]))
            i += 1
            continue

        # Horizontal rule
        if stripped == "---":
            flush_bullets()
            story.append(rule(weight=0.75))
            i += 1
            continue

        # Bullet
        if stripped.startswith("- "):
            bullet_buf.append(stripped[2:])
            i += 1
            continue

        # Blank line
        if not stripped:
            flush_bullets()
            story.append(Spacer(1, 4))
            i += 1
            continue

        # Normal paragraph
        flush_bullets()
        story.append(Paragraph(inline_format(stripped), styles["body"]))
        i += 1

    flush_bullets()
    flush_code()
    return story


# ── Build PDF ─────────────────────────────────────────────────────────────────

def build_pdf():
    doc = SimpleDocTemplate(
        OUTPUT,
        pagesize=A4,
        leftMargin=2.2 * cm,
        rightMargin=2.2 * cm,
        topMargin=2.0 * cm,
        bottomMargin=2.0 * cm,
        title="Blueprint Copilot – User Manual",
        author="God's Studio",
    )

    story = parse_readme(README)
    doc.build(story)
    print(f"PDF written to: {OUTPUT}")


if __name__ == "__main__":
    build_pdf()
