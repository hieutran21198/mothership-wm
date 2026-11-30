#ifndef MOTHERSHIP_INPUT_POPUP_H
#define MOTHERSHIP_INPUT_POPUP_H

// Placement of an input-method candidate popup, in logical layout px.
struct input_popup_rect { int x, y, width, height; };

static inline int input_popup_clamp(int value, int low, int high) {
	if (value > high) value = high;
	return value < low ? low : value;
}

// Below the caret, starting at its left edge. Flip above the caret when the
// popup does not fit below and there is more room above. Then slide it
// inside the output; a popup larger than the output keeps its top-left
// corner inside.
static inline struct input_popup_rect input_popup_place(struct input_popup_rect caret,
		int width, int height, struct input_popup_rect output) {
	struct input_popup_rect popup = { caret.x, caret.y + caret.height, width, height };
	int below = output.y + output.height - (caret.y + caret.height);
	int above = caret.y - output.y;
	if (below < height && above > below) popup.y = caret.y - height;
	popup.x = input_popup_clamp(popup.x, output.x, output.x + output.width - width);
	popup.y = input_popup_clamp(popup.y, output.y, output.y + output.height - height);
	return popup;
}

#endif
