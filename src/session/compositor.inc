#include <QScopeGuard>
// The session owns only the listening socket. Each compositor owns its
// accepted connections and all Wayland objects for one generation.
#include <sys/prctl.h>
#include <sys/wait.h>

static volatile sig_atomic_t childPid, stopping;
static void forwardSignal(int sig) {
    if (sig != SIGHUP)
        stopping = 1;
    if (childPid > 0)
        kill(childPid, sig);
}

static int superviseCompositor(char **command) {
    auto name = "neonbox-" + QByteArray::number(getpid());
    auto dir = qgetenv("XDG_RUNTIME_DIR");
    auto path = dir + "/" + name;
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (!dir.startsWith('/') || path.size() + 20 >= sizeof addr.sun_path)
        return 1;
    strcpy(addr.sun_path, path.constData());
    int listener = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK, 0);
    if (listener < 3 || bind(listener, (sockaddr *)&addr, sizeof addr) < 0) {
        perror("NeonBox listener");
        return 1;
    }
    auto cleanup = qScopeGuard([&] { unlink(addr.sun_path); close(listener); });
    if (listen(listener, 128) < 0)
        return 1;
    qputenv("NEONBOX_LISTENER", QByteArray::number(listener));
    qputenv("NEONBOX_DISPLAY", name);
    qunsetenv("NEONBOX_REPLACED");
    const pid_t owner = getpid();
    for (int sig : {SIGTERM, SIGINT, SIGHUP})
        signal(sig, forwardSignal);
    for (;;) {
        pid_t pid = fork();
        if (pid == 0) {
            for (int sig : {SIGTERM, SIGINT, SIGHUP})
                signal(sig, SIG_DFL);
            if (prctl(PR_SET_PDEATHSIG, SIGTERM) < 0 || getppid() != owner)
                _exit(1);
            execv(command[0], command);
            perror("NeonBox compositor");
            _exit(127);
        }
        if (pid < 0)
            return 1;
        childPid = pid;
        if (stopping)
            kill(pid, SIGTERM);
        int status;
        while (waitpid(pid, &status, 0) < 0)
            if (errno != EINTR)
                return 1;
        childPid = 0;
        if (!WIFEXITED(status))
            return 128 + WTERMSIG(status);
        // Never restart on a crash, signal or ordinary logout.
        if (stopping || WEXITSTATUS(status) != 76)
            return WEXITSTATUS(status);
        qputenv("NEONBOX_REPLACED", "1");
        qunsetenv("NEONBOX_INTERRUPTED");
    }
}
