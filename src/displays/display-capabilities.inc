// CTA-861 HDR static metadata is a sink capability, not compositor support.
static S hdrFormats(const QByteArray &edid) {
    if (edid.size() < 128 || !edid.startsWith(QByteArray::fromHex("00ffffffffffff00")))
        return {};
    auto bytes = reinterpret_cast<const unsigned char *>(edid.constData());
    int blocks = bytes[126] + 1;
    if (edid.size() < blocks * 128) return {};
    L formats;
    for (int i = 0; i < blocks; ++i) {
        auto block = bytes + 128 * i;
        unsigned sum = 0;
        for (int j = 0; j < 128; ++j) sum += block[j];
        if (sum % 256) return {};
        if (!i || block[0] != 2 || block[1] < 3) continue;
        int limit = block[2];
        if (limit < 4 || limit > 127) continue;
        for (int p = 4; p < limit;) {
            int tag = block[p] >> 5, len = block[p++] & 31;
            if (p + len > limit) return {};
            if (tag == 7 && len >= 3 && block[p] == 6) {
                if (block[p + 1] & 4) formats << "PQ";
                if (block[p + 1] & 8) formats << "HLG";
            }
            p += len;
        }
    }
    formats.removeDuplicates();
    return formats.isEmpty() ? "No PQ or HLG advertised" : formats.join(" / ");
}
static S monitorHdr(const S &connector) {
    QDir drm("/sys/class/drm");
    L found;
    for (auto entry : drm.entryList({"card*-*"}, QDir::Dirs))
        if (entry.section('-', 1) == connector)
            found << drm.filePath(entry + "/edid");
    if (found.size() != 1) return {};
    QFile edid(found.first());
    return edid.open(QIODevice::ReadOnly) ? hdrFormats(edid.read(32768)) : S();
}
static double wireScale(double scale) {
    return wl_fixed_to_double(wl_fixed_from_double(scale));
}
