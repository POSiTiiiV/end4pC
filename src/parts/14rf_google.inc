// Google Calendar and Google Tasks (scripts/google_sync.py): a sync every five minutes and soon after a change. The script gets the tasks from here and
// prints what to change in them; only the shell writes its own files.
// Included by main.cpp inside its anonymous namespace; include order matters.

void googleNow() {  // a tab that shows them was opened
    if (const auto now = std::chrono::steady_clock::now(); g_google.due - now < std::chrono::minutes(4)) g_google.due = now;
}
std::string googleFlat(std::string s) {
    std::replace(s.begin(), s.end(), '\t', ' ');
    return s;
}

// Each line changes a task only as far as it is still what the script was told: what was typed in the meantime stays, and goes to Google the next time.
void googleApply(App& app, const std::string& said) {
    std::vector<TodoItem>& items = app.todo.items;
    std::set<std::string> gone;
    bool tasks = false;
    std::istringstream in(said);
    for (std::string line; std::getline(in, line);) {
        const std::vector<std::string> f = splitTabs(line);
        if (f.size() < 2) continue;
        const auto it = std::find_if(items.begin(), items.end(), [&](const TodoItem& t) { return t.id == f[1]; });
        if (f[0] == "set" && f.size() == 8 && it != items.end()) {
            if (it->done == (f[2] == "d")) it->done = f[5] == "d";
            if (it->due == std::atoi(f[3].c_str())) it->due = std::atoi(f[6].c_str());
            if (googleFlat(it->text) == f[4]) it->text = f[7];
        } else if (f[0] == "del" && f.size() == 5 && it != items.end()) {
            if (it->done == (f[2] == "d") && it->due == std::atoi(f[3].c_str()) && googleFlat(it->text) == f[4]) items.erase(it);
        } else if (f[0] == "new" && f.size() == 5 && it == items.end()) {
            TodoItem t;
            t.done = f[2] == "d"; t.due = std::atoi(f[3].c_str()); t.text = f[4]; t.id = f[1];
            items.push_back(std::move(t));
        } else if (f[0] == "sync") {
            app.todo.sync = std::atoi(f[1].c_str());
            tasks = true;
        } else if (f[0] == "gone" && f.size() == 3) gone.insert(f[1] + "\t" + f[2]);
        else if (f[0] == "wrong") {
            if (f[1] != g_google.wrong && f[1] == "Sign in to Google again") runDetached({"notify-send", "-a", "end4pC", "Google Calendar and Tasks", i18n::tr("Sign in to Google again")});
            g_google.wrong = f[1];
        }
    }
    if (tasks) {
        app.todo.hover = -1;
        deskSave(app.todo);
        if (app.todo.open()) deskDraw(app, app.todo);
    }
    if (!gone.empty()) {
        std::string left;
        std::istringstream old(calSlurp("google-gone.txt"));
        for (std::string line; std::getline(old, line);) if (!line.empty() && !gone.count(line)) left += line + "\n";
        calWrite("google-gone.txt", left);
    }
    calReadSources();
    calSync(2);
}

void googleEvent(const OnlineEvent& ev) { g_google.said = ev.text; }

void googleTick(App& app, std::chrono::steady_clock::time_point now, int& timeoutMs) {
    GoogleSync& G = g_google;
    if (G.said && g_tasks.from < 0) {  // (not under a task that is being dragged)
        googleApply(app, *std::exchange(G.said, {}));
        G.busy = false;
        if (G.wrong == "No connection") G.due = std::min(G.due, now + std::chrono::minutes(1));
    }
    if (now >= G.looked) { G.looked = now + std::chrono::minutes(1); G.on = access((stateDir() + "/google/accounts.txt").c_str(), R_OK) == 0; }
    if (!G.on || G.busy) return;
    const auto due = std::max({G.due, g_tasks.goneUntil, g_cal.undoUntil});  // (while "Undo" shows, nothing is deleted at Google)
    if (now < due) {
        const int ms = static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(due - now).count()) + 1;
        timeoutMs = timeoutMs < 0 ? ms : std::min(timeoutMs, ms);
        return;
    }
    G.busy = true;
    G.due = now + std::chrono::minutes(5);
    std::string ask = "sync\t" + std::to_string(app.todo.sync) + "\n";
    for (const TodoItem& t : app.todo.items) ask += "task\t" + t.id + (t.done ? "\td\t" : "\tp\t") + std::to_string(t.due) + "\t" + googleFlat(t.text) + "\n";
    std::istringstream gone(calSlurp("google-gone.txt"));
    for (std::string line; std::getline(gone, line);) if (!line.empty()) ask += "gone\t" + line + "\n";
    std::thread([ask, script = assetsDir() + "/../scripts/google_sync.py"] { onlinePost({"google", "", captureArgv({"timeout", "300", "python3", "-I", script, "sync"}, ask), ""}); }).detach();
}
