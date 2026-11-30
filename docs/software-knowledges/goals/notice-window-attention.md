# Notice which window in a Node needs attention

**Status:** Design approved by the owner 2026-11-30 ([Panel additions preview](../system/panel-additions-preview.html)). Implemented 2026-11-30 on private shell protocol v37 (see [Mark windows that need attention](../flows/mark-window-attention.md)); native acceptance is pending.

The desktop user working in a Node needs to see which of its windows asked
for attention, because an app that cannot take focus (a terminal bell, a
chat message, a finished build) otherwise goes unnoticed in the preview
lane or behind `+N`, and finding it means opening each window.

| Criterion | Observable success | Proven by |
| --- | --- | --- |
| G-ATTN-1 Mark | A window in the current Node that asks for attention without receiving focus shows a steady amber corner mark on its preview card. Focus stays where it was. | [F-ATTN-1](../flows/mark-window-attention.md#f-attn-1) |
| G-ATTN-2 Hidden | When the marked window has no visible card, `+N` carries the mark and its accessible description says how many hidden windows need attention. The mark also appears on that window's tile in the `+N` grid. | [F-ATTN-2](../flows/mark-window-attention.md#f-attn-2) |
| G-ATTN-3 Calm | The mark arrives with one pulse and then holds still. Nothing loops, rotates or moves the lane. Motion Off shows only the steady mark. | [F-ATTN-1](../flows/mark-window-attention.md#f-attn-1), [F-ATTN-4](../flows/mark-window-attention.md#f-attn-4) |
| G-ATTN-4 Clear | Focusing the window by any path clears its mark. Closing it removes the mark. Moving it to another Node or changing layout keeps the mark. | [F-ATTN-3](../flows/mark-window-attention.md#f-attn-3) |
| G-ATTN-5 Source | Only an activation request or a notification that resolves to exactly that window marks it. Ambiguous senders and Mothership notices mark nothing. | [F-ATTN-4](../flows/mark-window-attention.md#f-attn-4) |
