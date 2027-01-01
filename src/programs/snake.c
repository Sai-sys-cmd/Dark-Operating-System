#include "darkos.h"

// Text is twice as tall as it is wide, so a square is two characters.
#define WIDTH (SCREEN_COLS / 2)
#define HEIGHT (SCREEN_ROWS - 1) // the top row shows the score
#define CELLS (WIDTH * HEIGHT)

#define START_LENGTH 4
#define SLOWEST 120 // milliseconds per step
#define FASTEST 55

#define BEST_FILE "/etc/snake-best"

#define BLOCK ((char) 0xDB)
#define SHADE ((char) 0xB1)

struct point { int x, y; };

static const struct point UP = { 0, -1 }, DOWN = { 0, 1 }, LEFT = { -1, 0 }, RIGHT = { 1, 0 };

static struct point body[CELLS]; // a ring: the head moves on, the tail follows
static int head;                 // index of the head in it
static int length;
static struct point direction;
static struct point food;
static int best;

static struct point segment(int from_head) {
    return body[(head - from_head + CELLS) % CELLS];
}

static bool same(struct point a, struct point b) {
    return a.x == b.x && a.y == b.y;
}

static bool is_wall(struct point p) {
    return p.x <= 0 || p.x >= WIDTH - 1 || p.y <= 0 || p.y >= HEIGHT - 1;
}

static bool is_snake(struct point p, int count) {
    for (int i = 0; i < count; i++) {
        if (same(segment(i), p)) {
            return true;
        }
    }
    return false;
}

// Every free square is equally likely, so this doesn't get slow when there are
// only a few left. Returns false if there are none.
static bool place_food(void) {
    int free = (WIDTH - 2) * (HEIGHT - 2) - length;
    if (free <= 0) {
        return false;
    }

    int skip = random_between(0, free - 1);
    for (int i = 0; i < CELLS; i++) {
        struct point p = { i % WIDTH, i / WIDTH };
        if (!is_wall(p) && !is_snake(p, length) && skip-- == 0) {
            food = p;
            break;
        }
    }
    return true;
}

// ---- Best score -------------------------------------------------------------

static void load_best(void) {
    char text[12] = "";
    if (file_read(BEST_FILE, text, sizeof(text) - 1) < 0 || !str_to_int(text, &best)) {
        best = 0;
    }
}

static void save_best(void) {
    char text[12];
    str_format(text, sizeof(text), "%d", best);
    file_write(BEST_FILE, text, str_len(text));
}

// ---- Drawing ----------------------------------------------------------------

static void draw_square(struct point p, char character, uint8_t color) {
    screen_put(p.y + 1, p.x * 2, character, color);
    screen_put(p.y + 1, p.x * 2 + 1, character, color);
}

static void draw(void) {
    char text[40];

    screen_clear();
    str_format(text, sizeof(text), "Score: %d   Best: %d", length - START_LENGTH, best);
    screen_centered(0, text, PRINT_COLOR_WHITE);

    for (int i = 0; i < CELLS; i++) {
        struct point p = { i % WIDTH, i / WIDTH };
        if (is_wall(p)) {
            draw_square(p, SHADE, PRINT_COLOR_DARK_GRAY);
        }
    }
    draw_square(food, BLOCK, PRINT_COLOR_LIGHT_RED);
    for (int i = length - 1; i >= 0; i--) {
        draw_square(segment(i), BLOCK, i ? PRINT_COLOR_GREEN : PRINT_COLOR_LIGHT_GREEN);
    }
}

// ---- Playing ----------------------------------------------------------------

static const struct point *key_direction(int key) {
    switch (key) {
        case KEY_UP: case 'w': return &UP;
        case KEY_DOWN: case 's': return &DOWN;
        case KEY_LEFT: case 'a': return &LEFT;
        case KEY_RIGHT: case 'd': return &RIGHT;
        default: return NULL;
    }
}

// Moves one square. Returns false if that ended the game.
static bool step(void) {
    struct point next = { segment(0).x + direction.x, segment(0).y + direction.y };
    bool eating = same(next, food);

    // The end of the tail is about to move out of the way, unless it grows
    if (is_wall(next) || is_snake(next, eating ? length : length - 1)) {
        return false;
    }

    head = (head + 1) % CELLS;
    body[head] = next;
    if (eating) {
        length++;
        speaker_on(660);
        return place_food();
    }
    speaker_off();
    return true;
}

// Returns false if the player wants to quit
static bool play(void) {
    static const char *const pause_lines[] = { "P  continue", "Q  quit", NULL };
    struct point turns[2]; // pressed but not made yet, so quick double turns work
    int turn_count = 0;

    head = START_LENGTH - 1;
    length = START_LENGTH;
    direction = RIGHT;
    for (int i = 0; i < START_LENGTH; i++) {
        body[i] = (struct point) { WIDTH / 2 - START_LENGTH + i, HEIGHT / 2 };
    }
    place_food();

    do {
        draw();
        screen_show();
        int delay = SLOWEST - (length - START_LENGTH) * 2;
        sleep(delay > FASTEST ? delay : FASTEST);

        int key;
        while ((key = keyboard_try_read())) {
            const struct point *turn = key_direction(key);
            struct point before = turn_count ? turns[turn_count - 1] : direction;

            if (key == 'q' || key == KEY_ESCAPE) {
                return false;
            }
            if (key == 'p' && screen_ask("PAUSED", pause_lines, "p") == 'q') {
                return false;
            }
            // Only left or right from where it's going, never straight back
            if (turn && turn_count < 2 && turn->x * before.x + turn->y * before.y == 0) {
                turns[turn_count++] = *turn;
            }
        }

        if (turn_count > 0) {
            direction = turns[0];
            turns[0] = turns[1];
            turn_count--;
        }
    } while (step());

    speaker_on(140);
    sleep(250);
    speaker_off();
    return true;
}

int main(void) {
    static const char *const menu_lines[] = {
        "ENTER  play",
        "Q      quit",
        "",
        "Steer with the arrow keys or W, A, S and D.",
        "Eat the red squares. Don't hit the walls or yourself.",
        "P pauses.",
        NULL,
    };
    static const char *const end_lines[] = { "R  play again", "Q  quit", NULL };

    load_best();
    screen_begin();
    screen_clear();

    if (screen_ask("S N A K E", menu_lines, "\n") != 'q') {
        while (play()) {
            int score = length - START_LENGTH;
            bool record = score > best;
            if (record) {
                best = score;
                save_best();
            }

            draw();
            if (screen_ask(record ? "NEW BEST" : "GAME OVER", end_lines, "r") == 'q') {
                break;
            }
        }
    }

    screen_end();
    return 0;
}
