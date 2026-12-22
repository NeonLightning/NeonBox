class Selection : public QObject, public WayClient {
    using Offer = zwlr_data_control_offer_v1;
    using Device = zwlr_data_control_device_v1;
    using Manager = zwlr_data_control_manager_v1;
    using Source = zwlr_data_control_source_v1;
    Manager *manager = nullptr;
    wl_seat *seat = nullptr;
    Device *device = nullptr;
    std::map<Offer *, QList<QByteArray>> offers;
    std::map<Source *, QByteArray> sources;
    std::function<void(S)> accept;
    QSocketNotifier *notifier = nullptr;
    QSocketNotifier *reader = nullptr;
    QByteArray input;
    void endRead() {
        if (!reader)
            return;
        reader->setEnabled(false);
        close(reader->socket());
        reader->deleteLater();
        reader = nullptr;
        input.clear();
    }
    void readText(Offer *offer) {
        endRead();
        if (!offer || !accept)
            return;
        auto types = offers[offer];
        if (types.contains("x-kde-passwordManagerHint") || types.contains("application/x-keepassxc") ||
            types.contains("application/x-kde-passwordmanagerhint"))
            return;
        for (auto mime :
             {"text/plain;charset=utf-8", "text/plain;charset=UTF-8", "UTF8_STRING", "text/plain"}) {
            if (!types.contains(mime))
                continue;
            int fds[2];
            if (pipe2(fds, O_CLOEXEC) < 0)
                return;
            fcntl(fds[0], F_SETFL, O_NONBLOCK);
            zwlr_data_control_offer_v1_receive(offer, mime, fds[1]);
            close(fds[1]);
            reader = new QSocketNotifier(fds[0], QSocketNotifier::Read, this);
            connect(reader, &QSocketNotifier::activated, this, [this](int fd) {
                char chunk[8192];
                auto n = read(fd, chunk, sizeof(chunk));
                if (n < 0 && (errno == EINTR || errno == EAGAIN))
                    return;
                if (n > 0 && input.size() + n <= clipBytes) {
                    input.append(chunk, n);
                    return;
                }
                if (n == 0 && !input.contains('\0')) {
                    QStringDecoder decoder(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
                    S text = decoder(input);
                    if (!decoder.hasError() && accept)
                        accept(text);
                }
                endRead();
            });
            QTimer::singleShot(3000, reader, [this, current = reader] {
                if (reader == current)
                    endRead();
            });
            return;
        }
    }
    void global(uint32_t name, QByteArray interface, uint32_t version) override {
        if (interface == zwlr_data_control_manager_v1_interface.name)
            manager = bind<Manager>(name, zwlr_data_control_manager_v1_interface, 1);
        if (!seat && interface == wl_seat_interface.name)
            seat = bind<wl_seat>(name, wl_seat_interface, 1);
    }

  public:
    void start(std::function<void(S)> callback) {
        accept = callback;
        open();
        if (!seat || !manager)
            throw S("Wayland data control is unavailable.");
        device = zwlr_data_control_manager_v1_get_data_device(manager, seat);
        static const zwlr_data_control_offer_v1_listener types{
            [](void *p, Offer *, const char *type) { static_cast<QList<QByteArray> *>(p)->append(type); }};
        static const zwlr_data_control_device_v1_listener events{
            [](void *p, Device *, Offer *offer) {
                auto self = static_cast<Selection *>(p);
                zwlr_data_control_offer_v1_add_listener(offer, &types, &self->offers[offer]);
            },
            [](void *p, Device *, Offer *offer) {
                auto self = static_cast<Selection *>(p);
                self->readText(offer);
                if (offer) {
                    zwlr_data_control_offer_v1_destroy(offer);
                    self->offers.erase(offer);
                }
            },
            [](void *p, Device *) { static_cast<Selection *>(p)->stale = true; }, nullptr};
        zwlr_data_control_device_v1_add_listener(device, &events, this);
        notifier = new QSocketNotifier(wl_display_get_fd(display), QSocketNotifier::Read, this);
        connect(notifier, &QSocketNotifier::activated, this, [this] {
            if (wl_display_dispatch(display) < 0 || stale) {
                notifier->setEnabled(false);
                stale = true;
                return;
            }
            wl_display_flush(display);
        });
        wl_display_flush(display);
    }
    bool publish(QByteArray text, bool sensitive) {
        if (stale || !device || text.isEmpty() || text.size() > clipBytes)
            return false;
        auto source = zwlr_data_control_manager_v1_create_data_source(manager);
        sources[source] = text;
        static const zwlr_data_control_source_v1_listener writer{
            [](void *p, Source *source, const char *mime, int fd) {
                auto data = static_cast<Selection *>(p)->sources[source];
                if (QByteArray(mime) == "x-kde-passwordManagerHint")
                    data = "secret";
                QThreadPool::globalInstance()->start([data, fd] {
                    sigset_t mask, old;
                    sigemptyset(&mask);
                    sigaddset(&mask, SIGPIPE);
                    pthread_sigmask(SIG_BLOCK, &mask, &old);
                    fcntl(fd, F_SETFL, O_NONBLOCK);
                    QDeadlineTimer deadline(1500);
                    qsizetype pos = 0;
                    while (pos < data.size() && !deadline.hasExpired()) {
                        pollfd out{fd, POLLOUT, 0};
                        if (poll(&out, 1, int(deadline.remainingTime())) <= 0)
                            break;
                        auto n = write(fd, data.constData() + pos, data.size() - pos);
                        if (n <= 0)
                            break;
                        pos += n;
                    }
                    close(fd);
                    timespec zero{};
                    sigtimedwait(&mask, nullptr, &zero);
                    pthread_sigmask(SIG_SETMASK, &old, nullptr);
                });
            },
            [](void *p, Source *source) {
                static_cast<Selection *>(p)->sources.erase(source);
                zwlr_data_control_source_v1_destroy(source);
            }};
        zwlr_data_control_source_v1_add_listener(source, &writer, this);
        for (auto type : {"text/plain;charset=utf-8", "text/plain", "UTF8_STRING"})
            zwlr_data_control_source_v1_offer(source, type);
        if (sensitive)
            zwlr_data_control_source_v1_offer(source, "x-kde-passwordManagerHint");
        zwlr_data_control_device_v1_set_selection(device, source);
        return wl_display_flush(display) >= 0;
    }
    ~Selection() {
        endRead();
        for (auto &it : sources)
            zwlr_data_control_source_v1_destroy(it.first);
        for (auto &it : offers)
            zwlr_data_control_offer_v1_destroy(it.first);
        if (device)
            zwlr_data_control_device_v1_destroy(device);
        if (manager)
            zwlr_data_control_manager_v1_destroy(manager);
        if (seat)
            wl_seat_destroy(seat);
    }
};
