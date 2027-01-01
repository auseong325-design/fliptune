// Included by main.c. The title opens a small set of actions in the list
// band. The queue is a window onto the player's existing order. Neither
// overlay owns a second copy of the directory, track names or audio data.
static int tool, queue_cursor = -1, queue_top;
static uint32_t queue_revision;

static void hide_tools(void)
{
    tool = 0;
    if (marks==MARK_APPEND) marks=MARK_ON;
    queue_cursor = -1;
    touch_ctl = UI_CTL_NONE;
    select_used = true;
    force_all = true;
}

static void queue_scroll(int top)
{
    int max = player_queue_count() - UI_ROWS;
    if (top > max) top = max;
    if (top < 0) top = 0;
    queue_top = top;
    if (queue_cursor < top) queue_cursor = top;
    if (queue_cursor >= top + UI_ROWS) queue_cursor = top + UI_ROWS - 1;
}

static void queue_focus(int index)
{
    int total = player_queue_count();
    if (!total) { hide_tools(); return; }
    queue_cursor = index < 0 ? 0 : index >= total ? total-1 : index;
    if (queue_cursor < queue_top) queue_scroll(queue_cursor);
    if (queue_cursor >= queue_top + UI_ROWS) queue_scroll(queue_cursor - UI_ROWS + 1);
}

static void show_queue(void)
{
    if (!player_queue_count()) { say(T(T_NOTHING)); return; }
    pl_now_t now;
    player_now(&now);
    queue_revision = player_queue_serial();
    queue_cursor = now.order > 0 ? now.order-1 : 0;
    queue_scroll(queue_cursor-2);
    force_all = true;
}

static void queue_choose(int at)
{
    if (at < 0 || at >= player_queue_count()) return;
    if (at != queue_cursor) { queue_focus(at); return; }
    player_play_at(at);
    save_now();
}

static void sleep_step(void)
{
    static const int minutes[] = {0,15,30,60};
    static char timer[96];
    sleep_choice = (sleep_choice+1) % 4;
    sleep_end = now_ms() + 60000 * minutes[sleep_choice];
    snprintf(timer,sizeof(timer),TX("취침 예약  %d분", "Sleep in %d min"),minutes[sleep_choice]);
    say(sleep_choice ? timer : TX("취침 예약 해제", "Sleep off"));
}

static void song_words(void)
{
    pl_now_t now;
    player_now(&now);
    if (now.loaded) { pages_words(&now); force_all=true; }
    else say(T(T_NOTHING));
}

static void find_here(void)
{
    close_page();
    if (!pocket_search()) say(lib.kind==LIST_SETTINGS || lib.kind==LIST_LANGUAGES ?
        TX("폴더에서 검색하세요", "Open a folder first") : T(T_LOW_MEMORY));
    force_all=true;
}

static void offer_append(void)
{
    tool=1; // Default to Cancel. No changes until the user chooses Add.
    touch_ctl=UI_CTL_NONE;
    force_all=true;
}

static void run_tool(int slot)
{
    static uint8_t before_mute = 24;
    bool confirming=marks==MARK_APPEND;
    if (confirming && slot>=2) return; // Preview rows are not actions.
    ui_tool_t action = ui_tool(slot,page.mode,menu_context());
    if (action == TOOL_RECALL && !page.bookmark) return;
    hide_tools();
    switch (action)
    {
    case TOOL_SONG_ART: case TOOL_ALBUM_ART: case TOOL_RESET_ART: set_sleeve(action); break;
    case TOOL_PICK: close_page(); marks=MARK_ON; pick_notify(); break;
    case TOOL_LISTS:
        close_page();
        if (!ntr_list_folder() || !lib_open_folder(MUSIC_LISTS,NULL)) say(T(T_NO_CARD));
        else if (!lib.count) say(TX("저장된 목록 없음","No playlists"));
        else if (picks.n) say(TX("목록에 추가","Add to playlist"));
        break;
    case TOOL_PICK_ALL: pick_folder(); break;
    case TOOL_PICK_PLAY: close_page(); picked_play(); break;
    case TOOL_PICK_SAVE: picked_save(false); break;
    case TOOL_APPEND: picked_save(true); break;
    case TOOL_CLEAR: pick_clear(&picks); pick_notify(); break;
    case TOOL_CANCEL:
        if (!confirming) { pick_clear(&picks); marks=MARK_OFF; }
        break;
    case TOOL_SEARCH: find_here(); break;
    case TOOL_QUEUE: show_queue(); break;
    case TOOL_NOW: close_page(); show_playing(); break;
    case TOOL_ROOT: close_page(); lib_open_folder(LIB_ROOT,NULL); break;
    case TOOL_LYRICS:
    case TOOL_LEVELS:
    {
        int view = page.mode;
        close_page();
        if (action==TOOL_LYRICS && view!=VIEW_WORDS) song_words();
        if (action==TOOL_LEVELS && view!=VIEW_SCOPE) page.mode=VIEW_SCOPE;
        break;
    }
    case TOOL_MUTE:
        if (settings.volume)
        {
            before_mute = settings.volume;
            change_volume(-settings.volume);
        }
        else change_volume(before_mute);
        break;
    case TOOL_SLEEP:
        sleep_step();
        tool = slot+1; // tap again to cycle without going back through the title
        break;
    case TOOL_PREV: case TOOL_NEXT:
        pages_turn(action==TOOL_PREV ? -1 : 1);
        tool = slot+1;
        break;
    case TOOL_MARK: case TOOL_RECALL: pocket_mark(action==TOOL_RECALL); break;
    case TOOL_SLIDES: pocket_slides(); break;
    default: break;
    }
}

static void menu_title(void)
{
    if (tool || queue_cursor >= 0) hide_tools();
    else if (ui_has_menu(lib.kind)) { tool = 1; force_all = true; }
}

static void quick_keys(uint32_t down, uint32_t rep)
{
    if (down & KEY_B) { hide_tools(); return; }
    if (down & KEY_A)
    {
        if (tool) run_tool(tool-1);
        else queue_choose(queue_cursor);
        return;
    }
    if (tool)
    {
        int at = tool-1;
        if (rep & (KEY_LEFT | KEY_RIGHT)) at ^= 1;
        if (marks!=MARK_APPEND) {
            if (rep & KEY_UP) at = (at + UI_TOOLS - 2) % UI_TOOLS;
            if (rep & KEY_DOWN) at = (at + 2) % UI_TOOLS;
        }
        tool = at+1;
        return;
    }
    int total = player_queue_count();
    if (!total) { hide_tools(); return; }
    if (rep & KEY_UP) queue_focus((queue_cursor + total - 1) % total);
    if (rep & KEY_DOWN) queue_focus((queue_cursor + 1) % total);
    if (rep & KEY_LEFT) queue_focus(queue_cursor - UI_ROWS);
    if (rep & KEY_RIGHT) queue_focus(queue_cursor + UI_ROWS);
}
