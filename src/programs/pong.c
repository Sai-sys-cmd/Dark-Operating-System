#include "darkos.h"

// The game runs at a fixed 50 steps per second, so it plays the same on any
// machine. Positions are in 1/256ths of a character, so the ball can move at
// any speed and angle without needing floating point.

#define UNIT 256
#define STEP_MS 20

#define TOP 1 // row 0 shows the score
#define BOTTOM (SCREEN_ROWS - 1)
#define LEFT_COL 2
#define RIGHT_COL 77
#define PADDLE_SIZE 5
#define PADDLE_SPEED 110
#define SERVE_SPEED 130
#define MAX_SPEED 300
#define WINNING_SCORE 7
#define TRAIL 6

#define BLOCK ((char) 0xDB)
#define DOTTED ((char) 0xB3)
#define BALL 'O'

struct paddle {
    int y; // top edge
    int score;
};

struct ball {
    int x, y;
    int dx, dy;
};

static struct paddle left, right;
static struct ball ball;
static struct { int x, y; } trail[TRAIL];
static bool two_players;
static int serve_delay;  // steps until the ball moves
static int sound_steps;  // steps until the sound stops
static int aim;          // where on its paddle the computer tries to hit the ball

static void play_sound(uint32_t frequency, int steps) {
    speaker_on(frequency);
    sound_steps = steps;
}

// ---- Drawing ----------------------------------------------------------------

static void draw_game(void) {
    char score[32];

    screen_clear();
    for (int row = TOP; row <= BOTTOM; row += 2) {
        screen_put(row, SCREEN_COLS / 2, DOTTED, PRINT_COLOR_DARK_GRAY);
    }

    str_format(score, sizeof(score), "P1: %d   %s: %d", left.score, two_players ? "P2" : "CPU", right.score);
    screen_centered(0, score, PRINT_COLOR_WHITE);

    for (int i = 0; i < PADDLE_SIZE; i++) {
        screen_put(left.y / UNIT + i, LEFT_COL, BLOCK, PRINT_COLOR_RED);
        screen_put(right.y / UNIT + i, RIGHT_COL, BLOCK, PRINT_COLOR_RED);
    }

    for (int i = TRAIL - 1; i >= 0; i--) {
        screen_put(trail[i].y / UNIT, trail[i].x / UNIT, i < 2 ? 'o' : '.', i < 3 ? PRINT_COLOR_RED : PRINT_COLOR_DARK_GRAY);
    }
    screen_put(ball.y / UNIT, ball.x / UNIT, BALL, PRINT_COLOR_WHITE);
}

// ---- Playing ----------------------------------------------------------------

static void serve(int direction) {
    ball = (struct ball) {
        .x = SCREEN_COLS / 2 * UNIT,
        .y = random_between(TOP + 5, BOTTOM - 5) * UNIT,
        .dx = direction * SERVE_SPEED,
        .dy = random_between(-60, 60),
    };
    for (int i = 0; i < TRAIL; i++) {
        trail[i].x = ball.x;
        trail[i].y = ball.y;
    }
    serve_delay = 1000 / STEP_MS;
}

static void move_paddle(struct paddle *paddle, int distance) {
    paddle->y += distance;
    if (paddle->y < TOP * UNIT) {
        paddle->y = TOP * UNIT;
    }
    if (paddle->y > (BOTTOM + 1 - PADDLE_SIZE) * UNIT) {
        paddle->y = (BOTTOM + 1 - PADDLE_SIZE) * UNIT;
    }
}

static void move_players(void) {
    bool arrows = !two_players;

    if (keyboard_is_down(SCANCODE_W) || (arrows && keyboard_is_down(SCANCODE_UP))) {
        move_paddle(&left, -PADDLE_SPEED);
    }
    if (keyboard_is_down(SCANCODE_S) || (arrows && keyboard_is_down(SCANCODE_DOWN))) {
        move_paddle(&left, PADDLE_SPEED);
    }

    if (two_players) {
        if (keyboard_is_down(SCANCODE_I)) {
            move_paddle(&right, -PADDLE_SPEED);
        }
        if (keyboard_is_down(SCANCODE_K)) {
            move_paddle(&right, PADDLE_SPEED);
        }
        return;
    }

    // The computer only reacts once the ball is on its half, and is a bit
    // slower than you, so sharp angles beat it.
    if (ball.dx > 0 && ball.x > SCREEN_COLS / 2 * UNIT) {
        int distance = ball.y - (right.y + aim);
        int limit = PADDLE_SPEED * 3 / 4;
        move_paddle(&right, distance > limit ? limit : distance < -limit ? -limit : distance);
    }
}

// Bounces the ball if it hits this paddle. `direction` is where it goes next.
static void hit_paddle(struct paddle *paddle, int direction) {
    int half = PADDLE_SIZE * UNIT / 2;
    int offset = ball.y - (paddle->y + half); // from the middle of the paddle

    if (offset < -half - UNIT / 2 || offset > half + UNIT / 2) {
        return;
    }

    // Every hit makes it a little faster. The further from the middle, the
    // steeper the angle.
    int speed = (ball.dx < 0 ? -ball.dx : ball.dx) + 10;
    ball.dx = direction * (speed > MAX_SPEED ? MAX_SPEED : speed);
    ball.dy = offset * 130 / half;
    aim = random_between(UNIT, (PADDLE_SIZE - 1) * UNIT);
    play_sound(440, 2);
}

static void score(struct paddle *winner, int direction) {
    winner->score++;
    play_sound(180, 12);
    serve(direction);
}

static void move_ball(void) {
    if (serve_delay > 0) {
        serve_delay--;
        return;
    }

    for (int i = TRAIL - 1; i > 0; i--) {
        trail[i] = trail[i - 1];
    }
    trail[0].x = ball.x;
    trail[0].y = ball.y;

    int old_x = ball.x;
    ball.x += ball.dx;
    ball.y += ball.dy;

    if (ball.y < TOP * UNIT) {
        ball.y = 2 * TOP * UNIT - ball.y;
        ball.dy = -ball.dy;
        play_sound(220, 1);
    }
    if (ball.y >= (BOTTOM + 1) * UNIT) {
        ball.y = 2 * (BOTTOM + 1) * UNIT - 1 - ball.y;
        ball.dy = -ball.dy;
        play_sound(220, 1);
    }

    // Look at whether the ball crossed the paddle's column in this step, so it
    // can't skip over it at high speed.
    int left_edge = (LEFT_COL + 1) * UNIT;
    int right_edge = RIGHT_COL * UNIT - 1;
    if (ball.dx < 0 && old_x >= left_edge && ball.x < left_edge) {
        hit_paddle(&left, 1);
    } else if (ball.dx > 0 && old_x <= right_edge && ball.x > right_edge) {
        hit_paddle(&right, -1);
    }

    if (ball.x < 0) {
        score(&right, 1);
    } else if (ball.x >= SCREEN_COLS * UNIT) {
        score(&left, -1);
    }
}

// ---- Screens ----------------------------------------------------------------

static int ask(const char *title, const char *const *lines, const char *keys) {
    sound_steps = 0;
    return screen_ask(title, lines, keys);
}

// Returns false if the player wants to quit
static bool play(void) {
    static const char *const pause_lines[] = { "P  continue", "Q  quit", NULL };

    left = right = (struct paddle) { .y = (SCREEN_ROWS - PADDLE_SIZE) / 2 * UNIT };
    aim = PADDLE_SIZE * UNIT / 2;
    serve(random_between(0, 1) ? 1 : -1);

    while (left.score < WINNING_SCORE && right.score < WINNING_SCORE) {
        int key;
        while ((key = keyboard_try_read())) {
            if (key == 'q' || key == KEY_ESCAPE) {
                return false;
            }
            if (key == 'p' && ask("PAUSED", pause_lines, "p") == 'q') {
                return false;
            }
        }

        move_players();
        move_ball();
        if (sound_steps > 0 && --sound_steps == 0) {
            speaker_off();
        }

        draw_game();
        screen_show();
        sleep(STEP_MS);
    }
    return true;
}

int main(void) {
    static const char *const menu_lines[] = {
        "1  one player, against the computer",
        "2  two players                     ",
        "Q  quit                            ",
        "",
        "Player 1:  W and S  (or the arrow keys when playing alone)",
        "Player 2:  I and K",
        "P pauses. First to 7 wins.",
        NULL,
    };
    static const char *const end_lines[] = { "R  play again", "Q  quit", NULL };

    screen_begin();
    screen_clear();

    int choice = ask("P O N G", menu_lines, "12");
    if (choice != 'q') {
        two_players = choice == '2';

        while (play()) {
            draw_game();
            const char *winner = left.score > right.score ? "PLAYER 1 WINS"
                : two_players ? "PLAYER 2 WINS" : "THE COMPUTER WINS";
            if (ask(winner, end_lines, "r") == 'q') {
                break;
            }
        }
    }

    speaker_off();
    screen_end();
    return 0;
}
