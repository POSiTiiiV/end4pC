// The file dialog of a page: Files (its picker opens in front of Tools), else kdialog, else zenity.
class FilePick {
public:
    bool active() const { return proc.active(); }
    // `folder`: a folder of the home to begin in, if it is there. False when no dialog could be started.
    bool start(const char* windowTitle, const char* folder, const std::vector<std::string>& patterns, bool many) {
        title = windowTitle;
        dir = homeDir() + "/" + folder;
        if (access(dir.c_str(), R_OK) != 0) dir = homeDir();
        globs = patterns;
        multiple = many;
        stage = 0;
        return launch();
    }
    // True once, when the dialog has closed: `paths` has what was chosen (nothing when it was cancelled).
    bool finished(std::vector<std::string>& paths) {
        if (!proc.finished()) return false;
        const int code = proc.exitCode();
        if ((code == 127 || (stage == 0 && code == 2)) && stage < 2) {  // (not installed, or Files could not open)
            stage++;
            if (launch()) return false;
        }
        paths.clear();
        if (code == 0) paths = conv::parsePaths(proc.output());
        return true;
    }
    bool missing() const { return proc.exitCode() == 127; }  // no dialog is installed

private:
    bool launch() {
        std::vector<std::string> args;
        if (stage == 0) args = {projectDir() + "/build/end4pC-fil3s", "--pick", "--title", title, "--filter", joined(";")};
        else if (stage == 1) args = {"kdialog", "--title", title};
        else args = {"zenity", "--file-selection", "--title=" + title, "--filename=" + dir + "/", "--file-filter=" + joined(" ")};
        if (multiple) args.push_back("--multiple");
        if (multiple && stage == 1) args.push_back("--separate-output");
        if (multiple && stage == 2) args.push_back("--separator=\n");
        if (stage == 0) args.insert(args.end(), {"--", dir});
        if (stage == 1) args.insert(args.end(), {"--getopenfilename", dir + "/", joined(" ")});
        return proc.start(args, false);
    }
    std::string joined(const char* separator) const {
        std::string s;
        for (const std::string& glob : globs) s += (s.empty() ? "" : separator) + glob;
        return s;
    }

    conv::Proc proc;
    int stage = 0;
    std::string title, dir;
    std::vector<std::string> globs;
    bool multiple = false;
};
