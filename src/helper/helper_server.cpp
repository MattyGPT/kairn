#include "helper_server.h"

#include "core/kopia_parser.h"
#include "core/restore_planner.h"
#include "core/systemd_client.h"
#include "core/wrapper_config.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutexLocker>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QTextStream>
#include <QTimer>
#include <QUuid>
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace kairn {

namespace {

constexpr auto kKopiaBin = "/usr/bin/kopia";
constexpr auto kSystemctlBin = "/usr/bin/systemctl";
constexpr auto kFusermountBin = "/usr/bin/fusermount3";

constexpr qint64 kMaxPreviewBytes = 512 * 1024;
constexpr qint64 kMaxImagePreviewBytes = 16 * 1024 * 1024;
constexpr qint64 kNonImageBinaryStopBytes = 64 * 1024;
constexpr qint64 kMaxFailureLogBytes = 256 * 1024;
constexpr qsizetype kMaxStdinLineBytes = 4 * 1024 * 1024;

bool isSupportedImageMime(const QString &mime) {
    return mime == QStringLiteral("image/jpeg") || mime == QStringLiteral("image/png")
           || mime == QStringLiteral("image/webp") || mime == QStringLiteral("image/gif")
           || mime == QStringLiteral("image/bmp") || mime == QStringLiteral("image/svg+xml");
}

QString mimeFromExtension(const QString &fileName) {
    if (fileName.isEmpty())
        return {};
    const QString ext = QFileInfo(fileName).suffix().toLower();
    if (ext == QStringLiteral("jpg") || ext == QStringLiteral("jpeg"))
        return QStringLiteral("image/jpeg");
    if (ext == QStringLiteral("png"))
        return QStringLiteral("image/png");
    if (ext == QStringLiteral("webp"))
        return QStringLiteral("image/webp");
    if (ext == QStringLiteral("gif"))
        return QStringLiteral("image/gif");
    if (ext == QStringLiteral("bmp"))
        return QStringLiteral("image/bmp");
    if (ext == QStringLiteral("svg"))
        return QStringLiteral("image/svg+xml");
    if (ext == QStringLiteral("pdf"))
        return QStringLiteral("application/pdf");
    if (ext == QStringLiteral("zip"))
        return QStringLiteral("application/zip");
    if (ext == QStringLiteral("gz") || ext == QStringLiteral("tgz"))
        return QStringLiteral("application/gzip");
    if (ext == QStringLiteral("xz") || ext == QStringLiteral("zst") || ext == QStringLiteral("tar")
        || ext == QStringLiteral("7z") || ext == QStringLiteral("rar"))
        return QStringLiteral("application/x-archive");
    if (ext == QStringLiteral("mp4") || ext == QStringLiteral("m4v"))
        return QStringLiteral("video/mp4");
    if (ext == QStringLiteral("mov"))
        return QStringLiteral("video/quicktime");
    if (ext == QStringLiteral("mkv"))
        return QStringLiteral("video/x-matroska");
    if (ext == QStringLiteral("avi"))
        return QStringLiteral("video/x-msvideo");
    if (ext == QStringLiteral("webm"))
        return QStringLiteral("video/webm");
    if (ext == QStringLiteral("mp3"))
        return QStringLiteral("audio/mpeg");
    if (ext == QStringLiteral("flac"))
        return QStringLiteral("audio/flac");
    if (ext == QStringLiteral("wav"))
        return QStringLiteral("audio/wav");
    if (ext == QStringLiteral("ogg") || ext == QStringLiteral("opus"))
        return QStringLiteral("audio/ogg");
    if (ext == QStringLiteral("xlsx"))
        return QStringLiteral("application/vnd.openxmlformats-officedocument.spreadsheetml.sheet");
    if (ext == QStringLiteral("docx"))
        return QStringLiteral("application/vnd.openxmlformats-officedocument.wordprocessingml.document");
    if (ext == QStringLiteral("pptx"))
        return QStringLiteral("application/vnd.openxmlformats-officedocument.presentationml.presentation");
    if (ext == QStringLiteral("raw") || ext == QStringLiteral("cr2") || ext == QStringLiteral("nef")
        || ext == QStringLiteral("arw") || ext == QStringLiteral("dng"))
        return QStringLiteral("image/x-raw");
    if (ext == QStringLiteral("txt") || ext == QStringLiteral("md") || ext == QStringLiteral("log")
        || ext == QStringLiteral("json") || ext == QStringLiteral("yaml") || ext == QStringLiteral("yml")
        || ext == QStringLiteral("toml") || ext == QStringLiteral("xml") || ext == QStringLiteral("csv")
        || ext == QStringLiteral("ini") || ext == QStringLiteral("conf") || ext == QStringLiteral("sh")
        || ext == QStringLiteral("py") || ext == QStringLiteral("cpp") || ext == QStringLiteral("h")
        || ext == QStringLiteral("qml") || ext == QStringLiteral("js") || ext == QStringLiteral("ts")
        || ext == QStringLiteral("html") || ext == QStringLiteral("css"))
        return QStringLiteral("text/plain");
    return {};
}

bool containsNulInSample(const QByteArray &data) {
    const qsizetype sampleLen = qMin<qsizetype>(data.size(), 8192);
    for (qsizetype i = 0; i < sampleLen; ++i) {
        if (data.at(i) == '\0')
            return true;
    }
    return false;
}

QString detectImageMimeFromMagic(const QByteArray &data, bool finalCheck, const QString &extHint) {
    if (data.size() >= 3 && static_cast<unsigned char>(data.at(0)) == 0xFF
        && static_cast<unsigned char>(data.at(1)) == 0xD8
        && static_cast<unsigned char>(data.at(2)) == 0xFF) {
        return QStringLiteral("image/jpeg");
    }
    if (data.size() >= 8 && data.startsWith(QByteArrayLiteral("\x89PNG\r\n\x1a\n"))) {
        // A valid PNG is at least 33 bytes (8-byte sig + 25-byte IHDR chunk).
        // Mid-stream we upgrade the cap as soon as the signature appears; at finalization
        // require either >= 33 bytes or an explicit .png extension so truncated synthetic
        // 20-byte test stubs (like binary.bin) remain classified as non-image binary.
        if (!finalCheck || data.size() >= 33 || extHint == QStringLiteral("image/png"))
            return QStringLiteral("image/png");
    }
    if (data.size() >= 6 && (data.startsWith("GIF87a") || data.startsWith("GIF89a"))) {
        return QStringLiteral("image/gif");
    }
    if (data.size() >= 12 && data.startsWith("RIFF") && data.mid(8, 4) == "WEBP") {
        return QStringLiteral("image/webp");
    }
    if (data.size() >= 18 && data.at(0) == 'B' && data.at(1) == 'M') {
        const quint32 dibSize = static_cast<unsigned char>(data.at(14))
                                | (static_cast<quint32>(static_cast<unsigned char>(data.at(15))) << 8)
                                | (static_cast<quint32>(static_cast<unsigned char>(data.at(16))) << 16)
                                | (static_cast<quint32>(static_cast<unsigned char>(data.at(17))) << 24);
        if (dibSize == 12 || dibSize == 40 || dibSize == 52 || dibSize == 56 || dibSize == 64
            || dibSize == 108 || dibSize == 124) {
            return QStringLiteral("image/bmp");
        }
    }
    if (!containsNulInSample(data) && data.size() >= 4) {
        const QByteArray head = data.left(qMin<qsizetype>(data.size(), 1024)).trimmed();
        const QByteArray headLower = head.toLower();
        if (headLower.startsWith("<svg")
            || ((headLower.startsWith("<?xml") || headLower.startsWith("<!--")
                 || headLower.startsWith("<!doctype svg"))
                && headLower.contains("<svg"))) {
            return QStringLiteral("image/svg+xml");
        }
    }
    return {};
}

QString detectNonImageMimeFromMagic(const QByteArray &data, const QString &extHint, bool isBinary) {
    if (data.startsWith("%PDF-"))
        return QStringLiteral("application/pdf");
    if (data.size() >= 4 && data.startsWith(QByteArrayLiteral("\x7f""ELF")))
        return QStringLiteral("application/x-executable");
    if (data.size() >= 2 && static_cast<unsigned char>(data.at(0)) == 0x1F
        && static_cast<unsigned char>(data.at(1)) == 0x8B)
        return QStringLiteral("application/gzip");
    if (data.size() >= 4 && data.startsWith(QByteArrayLiteral("PK\x03\x04"))) {
        if (extHint.startsWith(QStringLiteral("application/vnd.")))
            return extHint;
        return QStringLiteral("application/zip");
    }
    if (data.size() >= 12 && data.mid(4, 4) == "ftyp") {
        if (extHint.startsWith(QStringLiteral("video/")))
            return extHint;
        return QStringLiteral("video/mp4");
    }
    if (!extHint.isEmpty() && !isSupportedImageMime(extHint))
        return extHint;
    return isBinary ? QStringLiteral("application/octet-stream") : QStringLiteral("text/plain");
}

QByteArray trimIncompleteUtf8Tail(QByteArray data) {
    if (data.isEmpty())
        return data;
    // Strip trailing partial UTF-8 sequence if a multi-byte character was cut mid-codepoint.
    qsizetype cont = 0;
    qsizetype i = data.size() - 1;
    while (i >= 0 && cont < 3 && (static_cast<unsigned char>(data.at(i)) & 0xC0) == 0x80) {
        --i;
        ++cont;
    }
    if (i >= 0) {
        const unsigned char lead = static_cast<unsigned char>(data.at(i));
        qsizetype expected = 1;
        if ((lead & 0x80) == 0x00)
            expected = 1;
        else if ((lead & 0xE0) == 0xC0)
            expected = 2;
        else if ((lead & 0xF0) == 0xE0)
            expected = 3;
        else if ((lead & 0xF8) == 0xF0)
            expected = 4;
        if (cont + 1 < expected)
            data.truncate(i);
    }
    return data;
}

void logStderr(const QString &msg) {
    QTextStream(stderr) << "[kairn-helper] " << msg << "\n";
}

QString generateJobId() {
    return QUuid::createUuid().toString(QUuid::WithoutBraces).left(12);
}

bool isValidSubpath(const QString &raw) {
    QString s = raw;
    while (s.startsWith('/'))
        s.remove(0, 1);
    while (s.endsWith('/'))
        s.chop(1);
    if (s.isEmpty() || s.size() > 4096 || s.startsWith('-') || validate::hasControlChars(s))
        return false;
    const QStringList parts = s.split('/', Qt::SkipEmptyParts);
    if (parts.isEmpty())
        return false;
    for (const QString &seg : parts) {
        if (seg == QStringLiteral(".") || seg == QStringLiteral(".."))
            return false;
    }
    return true;
}

QString normalizeSubpath(const QString &raw) {
    QString s = raw;
    while (s.startsWith('/'))
        s.remove(0, 1);
    while (s.endsWith('/'))
        s.chop(1);
    return s;
}

bool isValidIgnorePattern(const QString &pattern) {
    return !pattern.isEmpty() && pattern.size() <= 1024 && !validate::hasControlChars(pattern);
}

bool isValidCompressor(const QString &comp) {
    if (comp.isEmpty() || comp.size() > 64 || comp.startsWith('-') || validate::hasControlChars(comp))
        return false;
    static const QRegularExpression re(QStringLiteral("^[a-z0-9][a-z0-9-]*$"));
    return re.match(comp).hasMatch();
}

bool isValidTimeOfDay(const QString &tod) {
    if (tod == QStringLiteral("inherit"))
        return true;
    static const QRegularExpression re(QStringLiteral("^([01]?[0-9]|2[0-3]):[0-5][0-9]$"));
    return re.match(tod).hasMatch();
}

bool isValidDelayExpr(const QString &delay) {
    if (delay.isEmpty())
        return true;
    if (delay.size() > 64 || delay.startsWith('-') || validate::hasControlChars(delay))
        return false;
    static const QRegularExpression re(QStringLiteral("^[0-9A-Za-z .]+$"));
    return re.match(delay).hasMatch();
}

bool isValidSynologyRelativePath(const QString &rel) {
    if (rel.isEmpty() || rel.size() > 4096 || rel.startsWith('-') || rel.startsWith('/')
        || validate::hasControlChars(rel))
        return false;
    const QStringList parts = rel.split('/');
    for (const QString &seg : parts) {
        if (seg == QStringLiteral("..") || seg == QStringLiteral("."))
            return false;
    }
    return true;
}

bool isSafeFailureLogPath(const QString &path, HelperServer::Mode mode) {
    if (!validate::isValidAbsolutePath(path))
        return false;
    const QString cleaned = QDir::cleanPath(path);
    if (mode == HelperServer::Mode::User)
        return true;
    return cleaned == QStringLiteral("/var/lib/kopia-backup/last-failure.log")
           || cleaned.startsWith(QStringLiteral("/var/lib/kairn/"))
           || cleaned.startsWith(QStringLiteral("/var/log/kopia"));
}

bool isSystemProtectedPath(const QString &path) {
    const QString cleaned = QDir::cleanPath(path);
    if (cleaned == QStringLiteral("/"))
        return true;
    static const QStringList protectedPrefixes = {
        QStringLiteral("/etc"),  QStringLiteral("/boot"), QStringLiteral("/root"),
        QStringLiteral("/usr"),  QStringLiteral("/var"),  QStringLiteral("/lib"),
        QStringLiteral("/lib64"), QStringLiteral("/bin"), QStringLiteral("/sbin"),
        QStringLiteral("/sys"),  QStringLiteral("/proc"), QStringLiteral("/dev"),
    };
    for (const QString &prefix : protectedPrefixes) {
        if (cleaned == prefix || cleaned.startsWith(prefix + '/'))
            return true;
    }
    return false;
}

qint64 queryAvailableBytes(const QString &targetPath) {
    QString probe = QDir::cleanPath(targetPath);
    while (!probe.isEmpty() && !QFileInfo::exists(probe)) {
        const QString parent = QFileInfo(probe).path();
        if (parent == probe)
            break;
        probe = parent;
    }
    if (probe.isEmpty() || !QFileInfo::exists(probe))
        return -1;
    const QStorageInfo storage(probe);
    if (!storage.isValid())
        return -1;
    return storage.bytesAvailable();
}

void chownTreeToPkexecUser(const QString &destPath) {
    if (::geteuid() != 0 || isSystemProtectedPath(destPath) || !QFileInfo::exists(destPath))
        return;

    bool uidOk = false;
    bool gidOk = false;
    const unsigned long uidVal = qEnvironmentVariable("PKEXEC_UID").toULong(&uidOk);
    const unsigned long gidVal = qEnvironmentVariable("PKEXEC_GID").toULong(&gidOk);
    if (!uidOk || !gidOk || uidVal == 0 || gidVal == 0)
        return;

    const uid_t uid = static_cast<uid_t>(uidVal);
    const gid_t gid = static_cast<gid_t>(gidVal);

    auto applyLchown = [uid, gid](const QString &p) {
        const QByteArray encoded = QFile::encodeName(p);
        if (::lchown(encoded.constData(), uid, gid) != 0) {
            logStderr(QStringLiteral("lchown warning for %1: %2").arg(p, QString::fromLocal8Bit(strerror(errno))));
        }
    };

    applyLchown(destPath);
    if (QFileInfo(destPath).isDir()) {
        QDirIterator it(destPath, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                        QDirIterator::Subdirectories);
        while (it.hasNext()) {
            applyLchown(it.next());
        }
    }
}

bool appendRetentionFlag(const QJsonObject &params, const QString &jsonKey, const QString &cliFlag,
                         QStringList *args, QString *error) {
    if (!params.contains(jsonKey))
        return true;
    const QJsonValue v = params.value(jsonKey);
    if (v.isString()) {
        const QString s = v.toString();
        if (s == QStringLiteral("inherit")) {
            args->append(cliFlag + QStringLiteral("=inherit"));
            return true;
        }
        bool ok = false;
        const int n = s.toInt(&ok);
        if (!ok || n < 0 || n > 100000) {
            *error = QStringLiteral("Invalid value for ") + jsonKey;
            return false;
        }
        args->append(cliFlag + '=' + QString::number(n));
        return true;
    }
    if (v.isDouble()) {
        const int n = v.toInt(-1);
        if (n < 0 || n > 100000) {
            *error = QStringLiteral("Out-of-range integer for ") + jsonKey;
            return false;
        }
        args->append(cliFlag + '=' + QString::number(n));
        return true;
    }
    *error = QStringLiteral("Invalid type for ") + jsonKey;
    return false;
}

QString extractKopiaErrorText(const QByteArray &stdErr, const QByteArray &stdOut, const QString &fallback) {
    const QString errText = QString::fromUtf8(stdErr).trimmed();
    if (!errText.isEmpty())
        return RestorePlanner::redactSecrets(errText);
    const QString outText = QString::fromUtf8(stdOut).trimmed();
    if (!outText.isEmpty())
        return RestorePlanner::redactSecrets(outText);
    return fallback;
}

} // namespace

HelperServer::HelperServer(Mode mode, const QString &configPath, QObject *parent)
    : QObject(parent), m_mode(mode), m_configPath(configPath) {}

HelperServer::~HelperServer() {
    cleanupActiveJobs();
    cleanupActiveMounts();
    releaseMutationLock();
}

int HelperServer::runEventLoop() {
    m_eventLoopMode = true;

    const int flags = ::fcntl(STDIN_FILENO, F_GETFL, 0);
    if (flags >= 0) {
        ::fcntl(STDIN_FILENO, F_SETFL, flags | O_NONBLOCK);
    }

    m_stdinNotifier = new QSocketNotifier(STDIN_FILENO, QSocketNotifier::Read, this);
    connect(m_stdinNotifier, &QSocketNotifier::activated, this, &HelperServer::onStdinActivated);

    const int rc = QCoreApplication::exec();

    cleanupActiveJobs();
    cleanupActiveMounts();
    releaseMutationLock();
    m_eventLoopMode = false;
    return rc;
}

void HelperServer::requestGracefulShutdown() {
    if (m_shuttingDown)
        return;
    m_shuttingDown = true;

    if (m_stdinNotifier)
        m_stdinNotifier->setEnabled(false);

    cleanupActiveJobs();
    cleanupActiveMounts();
    releaseMutationLock();
    emit shutdownRequested();
}

void HelperServer::onStdinActivated() {
    if (m_shuttingDown)
        return;

    char buf[8192];
    for (;;) {
        const ssize_t n = ::read(STDIN_FILENO, buf, sizeof(buf));
        if (n > 0) {
            m_stdinBuffer.append(buf, static_cast<qsizetype>(n));
            if (m_stdinBuffer.size() > kMaxStdinLineBytes && !m_stdinBuffer.contains('\n')) {
                sendResponse(RpcResponse::failure(0, rpc::kErrParse,
                                                  QStringLiteral("JSON-RPC request line exceeds maximum length.")));
                requestGracefulShutdown();
                return;
            }
            for (;;) {
                const qsizetype nl = m_stdinBuffer.indexOf('\n');
                if (nl < 0)
                    break;
                const QByteArray line = m_stdinBuffer.left(nl).trimmed();
                m_stdinBuffer.remove(0, nl + 1);
                if (!line.isEmpty())
                    processIncomingLine(line);
                if (m_shuttingDown)
                    return;
            }
        } else if (n == 0) {
            // Stdin EOF: parent broker closed pipe or exited.
            if (!m_stdinBuffer.trimmed().isEmpty()) {
                processIncomingLine(m_stdinBuffer.trimmed());
                m_stdinBuffer.clear();
            }
            requestGracefulShutdown();
            return;
        } else {
            if (errno == EAGAIN || errno == EWOULDBLOCK)
                break;
            if (errno == EINTR)
                continue;
            requestGracefulShutdown();
            return;
        }
    }
}

void HelperServer::processIncomingLine(const QByteArray &line) {
    RpcRequest req;
    QString parseErr;
    if (!RpcRequest::parseLine(line, &req, &parseErr)) {
        sendResponse(RpcResponse::failure(0, rpc::kErrParse, parseErr));
        return;
    }

    dispatchRequest(req, [this](const RpcResponse &resp) { sendResponse(resp); });
}

RpcResponse HelperServer::handleRequest(const RpcRequest &request) {
    RpcResponse result;
    bool completed = false;
    QEventLoop loop;

    dispatchRequest(request, [&result, &completed, &loop](const RpcResponse &resp) {
        result = resp;
        completed = true;
        if (loop.isRunning())
            loop.quit();
    });

    if (!completed)
        loop.exec();
    return result;
}

void HelperServer::sendResponse(const RpcResponse &response) {
    writeStdoutLine(response.toLine());
}

void HelperServer::sendNotification(const QString &method, const QJsonObject &params) {
    if (!m_eventLoopMode)
        return;
    RpcNotification notif;
    notif.method = method;
    notif.params = params;
    writeStdoutLine(notif.toLine());
}

void HelperServer::writeStdoutLine(const QByteArray &line) {
    const char *ptr = line.constData();
    qsizetype remaining = line.size();
    while (remaining > 0) {
        const ssize_t written = ::write(STDOUT_FILENO, ptr, static_cast<size_t>(remaining));
        if (written > 0) {
            ptr += written;
            remaining -= static_cast<qsizetype>(written);
        } else if (written < 0 && errno == EINTR) {
            continue;
        } else if (written < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            ::usleep(1000);
            continue;
        } else {
            break;
        }
    }
}

QString HelperServer::resolveConfigPath(const QJsonObject &params, QString *error) const {
    // If --config was specified at launch, pin it strictly for the entire session.
    if (!m_configPath.isEmpty()) {
        if (!validate::isValidConfigPath(m_configPath)) {
            if (error)
                *error = QStringLiteral("Invalid configured repository config path.");
            return {};
        }
        return m_configPath;
    }

    if (m_mode == Mode::System) {
        if (error)
            *error = QStringLiteral("System mode helper requires --config at startup.");
        return {};
    }

    const QString fromParam = params.value(QStringLiteral("configPath")).toString();
    if (!fromParam.isEmpty()) {
        if (!validate::isValidConfigPath(fromParam)) {
            if (error)
                *error = QStringLiteral("Invalid configPath parameter.");
            return {};
        }
        return fromParam;
    }

    const QString defaultUser = QDir::homePath() + QStringLiteral("/.config/kopia/repository.config");
    return defaultUser;
}

QStringList HelperServer::baseKopiaArgs(const QString &cfgPath) const {
    return {
        QStringLiteral("--config-file=") + cfgPath,
        QStringLiteral("--no-use-keyring"),
    };
}

bool HelperServer::acquireMutationLock(const QString &cfgPath, QString *error) {
    QMutexLocker locker(&m_mutationMutex);
    if (m_mutationActive) {
        if (error)
            *error = QStringLiteral("Another backup or repository modification is already in progress.");
        return false;
    }

    const QByteArray hash = QCryptographicHash::hash(cfgPath.toUtf8(), QCryptographicHash::Sha256).toHex().left(16);
    QString lockDir;
    if (m_mode == Mode::System && QFileInfo(QStringLiteral("/run/lock")).isWritable()) {
        lockDir = QStringLiteral("/run/lock");
    } else {
        lockDir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
        if (lockDir.isEmpty() || !QFileInfo(lockDir).isWritable())
            lockDir = QDir::tempPath();
    }

    const QString lockPath = QStringLiteral("%1/kairn-helper-%2-%3.lock")
                                 .arg(lockDir, QString::number(::geteuid()), QString::fromLatin1(hash));
    const QByteArray encoded = QFile::encodeName(lockPath);
    const int fd = ::open(encoded.constData(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
    if (fd < 0) {
        if (error)
            *error = QStringLiteral("Failed to open concurrency lockfile: ") + QString::fromLocal8Bit(strerror(errno));
        return false;
    }

    if (::flock(fd, LOCK_EX | LOCK_NB) != 0) {
        const int errCode = errno;
        ::close(fd);
        if (error) {
            if (errCode == EWOULDBLOCK || errCode == EAGAIN)
                *error = QStringLiteral("Another kairn-helper process is currently modifying this repository.");
            else
                *error = QStringLiteral("Failed to lock concurrency lockfile: ") + QString::fromLocal8Bit(strerror(errCode));
        }
        return false;
    }

    m_lockFd = fd;
    m_mutationActive = true;
    return true;
}

void HelperServer::releaseMutationLock() {
    QMutexLocker locker(&m_mutationMutex);
    if (m_lockFd >= 0) {
        ::flock(m_lockFd, LOCK_UN);
        ::close(m_lockFd);
        m_lockFd = -1;
    }
    m_mutationActive = false;
}

HelperServer::CommandResult HelperServer::runCommandSync(const QString &binaryPath, const QStringList &args,
                                                         int timeoutMs) const {
    CommandResult res;
    QProcess proc;
    proc.setProgram(binaryPath);
    proc.setArguments(args);
    proc.setInputChannelMode(QProcess::ManagedInputChannel);
    proc.start(QIODevice::ReadWrite);
    if (!proc.waitForStarted(10000)) {
        res.errorString = QStringLiteral("Failed to start %1: %2").arg(binaryPath, proc.errorString());
        return res;
    }
    res.started = true;
    proc.closeWriteChannel();

    if (!proc.waitForFinished(timeoutMs)) {
        res.timedOut = true;
        proc.terminate();
        if (!proc.waitForFinished(2000))
            proc.kill();
        proc.waitForFinished(1000);
        res.errorString = QStringLiteral("Command timed out: ") + binaryPath;
        res.stdOut = proc.readAllStandardOutput();
        res.stdErr = proc.readAllStandardError();
        return res;
    }

    res.exitCode = proc.exitCode();
    res.exitStatus = proc.exitStatus();
    res.stdOut = proc.readAllStandardOutput();
    res.stdErr = proc.readAllStandardError();
    return res;
}

void HelperServer::cleanupActiveJobs() {
    const auto jobs = m_activeJobs.values();
    m_activeJobs.clear();
    for (ActiveJob *job : jobs) {
        job->cancelled = true;
        if (job->process) {
            job->process->disconnect(this);
            if (job->process->state() != QProcess::NotRunning) {
                job->process->terminate();
                if (!job->process->waitForFinished(2000)) {
                    job->process->kill();
                    job->process->waitForFinished(1000);
                }
            }
            delete job->process;
            job->process = nullptr;
        }
        delete job;
    }
}

bool HelperServer::unmountPath(const QString &mountPoint, bool lazyFallback) {
    if (!validate::isValidAbsolutePath(mountPoint))
        return false;
    CommandResult res = runCommandSync(QString::fromLatin1(kFusermountBin), {QStringLiteral("-u"), mountPoint}, 5000);
    if (res.started && !res.timedOut && res.exitStatus == QProcess::NormalExit && res.exitCode == 0)
        return true;
    if (lazyFallback) {
        res = runCommandSync(QString::fromLatin1(kFusermountBin), {QStringLiteral("-uz"), mountPoint}, 5000);
        return res.started && !res.timedOut && res.exitStatus == QProcess::NormalExit && res.exitCode == 0;
    }
    return false;
}

void HelperServer::cleanupActiveMounts() {
    const auto mounts = m_activeMounts.values();
    m_activeMounts.clear();
    for (const ActiveMount &m : mounts) {
        unmountPath(m.mountPoint, true);
        if (m.process) {
            m.process->disconnect(this);
            if (m.process->state() != QProcess::NotRunning) {
                m.process->terminate();
                if (!m.process->waitForFinished(2000)) {
                    m.process->kill();
                    m.process->waitForFinished(1000);
                }
            }
            delete m.process;
        }
    }
}

void HelperServer::dispatchRequest(const RpcRequest &request, Responder respond) {
    if (!rpc::isAllowedMethod(request.method)) {
        respond(RpcResponse::failure(request.id, rpc::kErrMethodNotFound,
                                     QStringLiteral("Method not allowed: ") + request.method));
        return;
    }

    const QString &m = request.method;
    if (m == QLatin1String(rpc::methods::kPing)) {
        respond(handlePing(request));
        return;
    }
    if (m == QLatin1String(rpc::methods::kShutdown)) {
        respond(RpcResponse::success(request.id, QJsonObject{{"shutdown", true}}));
        QTimer::singleShot(0, this, &HelperServer::requestGracefulShutdown);
        return;
    }
    if (m == QLatin1String(rpc::methods::kRepoStatus)) {
        respond(handleRepoStatus(request));
        return;
    }
    if (m == QLatin1String(rpc::methods::kSnapshotList)) {
        respond(handleSnapshotList(request));
        return;
    }
    if (m == QLatin1String(rpc::methods::kSnapshotLs)) {
        respond(handleSnapshotLs(request));
        return;
    }
    if (m == QLatin1String(rpc::methods::kSnapshotVersions)) {
        handleSnapshotVersions(request, std::move(respond));
        return;
    }
    if (m == QLatin1String(rpc::methods::kSnapshotEstimate)) {
        handleSnapshotEstimate(request, std::move(respond));
        return;
    }
    if (m == QLatin1String(rpc::methods::kSnapshotDiff)) {
        respond(handleSnapshotDiff(request));
        return;
    }
    if (m == QLatin1String(rpc::methods::kSnapshotPreview)) {
        handleSnapshotPreview(request, std::move(respond));
        return;
    }
    if (m == QLatin1String(rpc::methods::kContentStats)) {
        respond(handleContentStats(request));
        return;
    }
    if (m == QLatin1String(rpc::methods::kBlobStats)) {
        respond(handleBlobStats(request));
        return;
    }
    if (m == QLatin1String(rpc::methods::kMaintenanceInfo)) {
        respond(handleMaintenanceInfo(request));
        return;
    }
    if (m == QLatin1String(rpc::methods::kPolicyShow)) {
        respond(handlePolicyShow(request));
        return;
    }
    if (m == QLatin1String(rpc::methods::kPolicyList)) {
        respond(handlePolicyList(request));
        return;
    }
    if (m == QLatin1String(rpc::methods::kFailureLog)) {
        respond(handleFailureLog(request));
        return;
    }
    if (m == QLatin1String(rpc::methods::kBackupStart)) {
        handleBackupStart(request, std::move(respond));
        return;
    }
    if (m == QLatin1String(rpc::methods::kBackupCancel)) {
        respond(handleBackupCancel(request));
        return;
    }
    if (m == QLatin1String(rpc::methods::kRestoreRun)) {
        handleRestoreRun(request, std::move(respond));
        return;
    }
    if (m == QLatin1String(rpc::methods::kMountStart)) {
        respond(handleMountStart(request));
        return;
    }
    if (m == QLatin1String(rpc::methods::kMountStop)) {
        respond(handleMountStop(request));
        return;
    }
    if (m == QLatin1String(rpc::methods::kPolicySet)) {
        respond(handlePolicySet(request));
        return;
    }
    if (m == QLatin1String(rpc::methods::kSnapshotPin)) {
        respond(handleSnapshotPin(request));
        return;
    }
    if (m == QLatin1String(rpc::methods::kSnapshotDelete)) {
        respond(handleSnapshotDelete(request));
        return;
    }
    if (m == QLatin1String(rpc::methods::kMaintenanceRun)) {
        handleMaintenanceRun(request, std::move(respond));
        return;
    }
    if (m == QLatin1String(rpc::methods::kSnapshotVerify)) {
        handleSnapshotVerify(request, std::move(respond));
        return;
    }
    if (m == QLatin1String(rpc::methods::kSourcesApply)) {
        respond(handleSourcesApply(request));
        return;
    }
    if (m == QLatin1String(rpc::methods::kScheduleApply)) {
        respond(handleScheduleApply(request));
        return;
    }
    if (m == QLatin1String(rpc::methods::kScheduleSetPaused)) {
        respond(handleScheduleSetPaused(request));
        return;
    }

    respond(RpcResponse::failure(request.id, rpc::kErrMethodNotFound,
                                 QStringLiteral("Unknown method: ") + request.method));
}

// ============================================================================
// Read-only method handlers
// ============================================================================

RpcResponse HelperServer::handlePing(const RpcRequest &req) {
    return RpcResponse::success(req.id, QJsonObject{
                                            {"ok", true},
                                            {"mode", m_mode == Mode::System ? QStringLiteral("system") : QStringLiteral("user")},
                                            {"configPath", m_configPath},
                                            {"pid", static_cast<qint64>(::getpid())},
                                            {"uid", static_cast<qint64>(::geteuid())},
                                            {"version", QStringLiteral("0.1.0")},
                                        });
}

RpcResponse HelperServer::handleRepoStatus(const RpcRequest &req) {
    QString cfgErr;
    const QString cfg = resolveConfigPath(req.params, &cfgErr);
    if (cfg.isEmpty())
        return RpcResponse::failure(req.id, rpc::kErrValidation, cfgErr);

    QStringList args = {QStringLiteral("repository"), QStringLiteral("status"), QStringLiteral("--json")};
    args.append(baseKopiaArgs(cfg));

    const CommandResult res = runCommandSync(QString::fromLatin1(kKopiaBin), args, 30000);
    if (!res.started || res.timedOut)
        return RpcResponse::failure(req.id, rpc::kErrKopiaFailed, res.errorString);
    if (res.exitStatus != QProcess::NormalExit || res.exitCode != 0) {
        return RpcResponse::failure(req.id, rpc::kErrKopiaFailed,
                                    extractKopiaErrorText(res.stdErr, res.stdOut,
                                                          QStringLiteral("kopia repository status failed")));
    }

    QString parseErr;
    RepoStatus status = KopiaParser::parseRepoStatus(res.stdOut, &parseErr);
    if (!parseErr.isEmpty())
        return RpcResponse::failure(req.id, rpc::kErrKopiaFailed, parseErr);
    if (status.configFile.isEmpty())
        status.configFile = cfg;
    status.connected = true;
    return RpcResponse::success(req.id, status.toJson());
}

RpcResponse HelperServer::handleSnapshotList(const RpcRequest &req) {
    QString cfgErr;
    const QString cfg = resolveConfigPath(req.params, &cfgErr);
    if (cfg.isEmpty())
        return RpcResponse::failure(req.id, rpc::kErrValidation, cfgErr);

    const QString source = req.params.value(QStringLiteral("source")).toString();
    if (!source.isEmpty() && !validate::isValidPolicyTarget(source))
        return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid snapshot source filter."));

    const bool all = req.params.value(QStringLiteral("all")).toBool(true);
    const bool incomplete = req.params.value(QStringLiteral("incomplete")).toBool(false);
    const int maxResults = req.params.value(QStringLiteral("maxResults")).toInt(0);
    if (maxResults < 0 || maxResults > 100000)
        return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid maxResults parameter."));

    QStringList args = {
        QStringLiteral("snapshot"),
        QStringLiteral("list"),
        QStringLiteral("--storage-stats"),
        QStringLiteral("--retention"),
        QStringLiteral("--json"),
    };
    args.append(baseKopiaArgs(cfg));
    if (all && source.isEmpty())
        args.append(QStringLiteral("-a"));
    if (incomplete)
        args.append(QStringLiteral("-i"));
    if (maxResults > 0)
        args.append(QStringLiteral("--max-results=") + QString::number(maxResults));
    if (!source.isEmpty())
        args.append(source);

    const CommandResult res = runCommandSync(QString::fromLatin1(kKopiaBin), args, 60000);
    if (!res.started || res.timedOut)
        return RpcResponse::failure(req.id, rpc::kErrKopiaFailed, res.errorString);
    if (res.exitStatus != QProcess::NormalExit || res.exitCode != 0) {
        return RpcResponse::failure(req.id, rpc::kErrKopiaFailed,
                                    extractKopiaErrorText(res.stdErr, res.stdOut,
                                                          QStringLiteral("kopia snapshot list failed")));
    }

    QString parseErr;
    const QList<SnapshotInfo> snaps = KopiaParser::parseSnapshotList(res.stdOut, &parseErr);
    if (!parseErr.isEmpty())
        return RpcResponse::failure(req.id, rpc::kErrKopiaFailed, parseErr);

    QJsonArray arr;
    for (const SnapshotInfo &s : snaps)
        arr.append(s.toJson());
    return RpcResponse::success(req.id, QJsonObject{{"snapshots", arr}});
}

RpcResponse HelperServer::handleSnapshotLs(const RpcRequest &req) {
    QString cfgErr;
    const QString cfg = resolveConfigPath(req.params, &cfgErr);
    if (cfg.isEmpty())
        return RpcResponse::failure(req.id, rpc::kErrValidation, cfgErr);

    const QString objectId = req.params.value(QStringLiteral("objectId")).toString();
    if (!validate::isValidObjectId(objectId))
        return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid objectId."));

    QString parentPath = req.params.value(QStringLiteral("parentPath")).toString();
    if (parentPath.isEmpty())
        parentPath = req.params.value(QStringLiteral("path")).toString();
    if (validate::hasControlChars(parentPath))
        return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid parentPath."));

    // Prefer `kopia show <objectId>` JSON directory stream for exact space/unicode handling.
    QStringList showArgs = {QStringLiteral("show")};
    showArgs.append(baseKopiaArgs(cfg));
    showArgs.append(objectId);

    const CommandResult showRes = runCommandSync(QString::fromLatin1(kKopiaBin), showArgs, 60000);
    QList<DirEntry> entries;
    bool parsed = false;

    if (showRes.started && !showRes.timedOut && showRes.exitStatus == QProcess::NormalExit && showRes.exitCode == 0) {
        QString parseErr;
        if (showRes.stdOut.contains("\"kopia:directory\"") || showRes.stdOut.contains("\"entries\"")) {
            entries = KopiaParser::parseShowDirectory(showRes.stdOut, parentPath, &parseErr);
            if (parseErr.isEmpty())
                parsed = true;
        }
    }

    if (!parsed) {
        // Fallback to `kopia ls -l -o <objectId>`.
        QStringList lsArgs = {QStringLiteral("ls"), QStringLiteral("-l"), QStringLiteral("-o")};
        lsArgs.append(baseKopiaArgs(cfg));
        lsArgs.append(objectId);

        const CommandResult lsRes = runCommandSync(QString::fromLatin1(kKopiaBin), lsArgs, 60000);
        if (!lsRes.started || lsRes.timedOut)
            return RpcResponse::failure(req.id, rpc::kErrKopiaFailed, lsRes.errorString);
        if (lsRes.exitStatus != QProcess::NormalExit || lsRes.exitCode != 0) {
            return RpcResponse::failure(req.id, rpc::kErrKopiaFailed,
                                        extractKopiaErrorText(lsRes.stdErr, lsRes.stdOut,
                                                              QStringLiteral("kopia ls failed")));
        }
        entries = KopiaParser::parseLsOutput(lsRes.stdOut, parentPath);
    }

    QJsonArray arr;
    for (const DirEntry &e : entries)
        arr.append(e.toJson());
    return RpcResponse::success(req.id, QJsonObject{{"objectId", objectId}, {"entries", arr}});
}

void HelperServer::handleSnapshotVersions(const RpcRequest &req, Responder respond) {
    QString cfgErr;
    const QString cfg = resolveConfigPath(req.params, &cfgErr);
    if (cfg.isEmpty()) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation, cfgErr));
        return;
    }

    QString source = req.params.value(QStringLiteral("source")).toString();
    if (source.isEmpty())
        source = req.params.value(QStringLiteral("sourcePath")).toString();
    if (!validate::isValidPolicyTarget(source) || source == QStringLiteral("global") || source == QStringLiteral("(global)")) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid source for snapshot.versions.")));
        return;
    }

    const QString rawSubpath = req.params.value(QStringLiteral("subpath")).toString();
    if (!isValidSubpath(rawSubpath)) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid subpath for snapshot.versions.")));
        return;
    }
    const QString subpath = normalizeSubpath(rawSubpath);
    const int maxSnapshots = qBound(1, req.params.value(QStringLiteral("maxSnapshots")).toInt(50), 500);

    const QString jobId = req.params.value(QStringLiteral("jobId")).toString().isEmpty()
                              ? generateJobId()
                              : req.params.value(QStringLiteral("jobId")).toString();
    if (validate::hasControlChars(jobId)) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid jobId.")));
        return;
    }

    // List snapshots for source first.
    QStringList listArgs = {QStringLiteral("snapshot"), QStringLiteral("list"), QStringLiteral("--json"),
                            QStringLiteral("--max-results=") + QString::number(maxSnapshots)};
    listArgs.append(baseKopiaArgs(cfg));
    listArgs.append(source);

    const CommandResult listRes = runCommandSync(QString::fromLatin1(kKopiaBin), listArgs, 60000);
    if (!listRes.started || listRes.timedOut || listRes.exitStatus != QProcess::NormalExit || listRes.exitCode != 0) {
        respond(RpcResponse::failure(req.id, rpc::kErrKopiaFailed,
                                     extractKopiaErrorText(listRes.stdErr, listRes.stdOut,
                                                           QStringLiteral("Failed to list snapshots for versions"))));
        return;
    }

    QString parseErr;
    QList<SnapshotInfo> snaps = KopiaParser::parseSnapshotList(listRes.stdOut, &parseErr);
    if (!parseErr.isEmpty()) {
        respond(RpcResponse::failure(req.id, rpc::kErrKopiaFailed, parseErr));
        return;
    }

    // Sort chronologically (oldest first) so we can mark changedFromPrevious accurately.
    std::sort(snaps.begin(), snaps.end(), [](const SnapshotInfo &a, const SnapshotInfo &b) {
        return a.startTime < b.startTime;
    });

    const qsizetype lastSlash = subpath.lastIndexOf('/');
    const QString parentSubdir = (lastSlash >= 0) ? subpath.left(lastSlash) : QString();
    const QString fileName = (lastSlash >= 0) ? subpath.mid(lastSlash + 1) : subpath;

    auto *job = new ActiveJob;
    job->jobId = jobId;
    job->requestId = req.id;
    job->kind = QStringLiteral("versions");
    job->holdsMutationLock = false;
    job->startedAt = QDateTime::currentDateTimeUtc();
    m_activeJobs.insert(jobId, job);

    // Run step-by-step asynchronously on the Qt event loop so backup.cancel can cancel mid-scan.
    struct VersionScanState {
        QList<SnapshotInfo> snaps;
        QList<FileVersion> versions;
        QString prevObjectId;
        int index = 0;
        QString cfg;
        QString source;
        QString subpath;
        QString parentSubdir;
        QString fileName;
        Responder respond;
    };

    auto state = std::make_shared<VersionScanState>();
    state->snaps = std::move(snaps);
    state->cfg = cfg;
    state->source = source;
    state->subpath = subpath;
    state->parentSubdir = parentSubdir;
    state->fileName = fileName;
    state->respond = std::move(respond);

    auto stepFn = std::make_shared<std::function<void()>>();
    *stepFn = [this, job, state, stepFn]() {
        if (m_shuttingDown || job->cancelled) {
            m_activeJobs.remove(job->jobId);
            const qint64 reqId = job->requestId;
            delete job;
            state->respond(RpcResponse::failure(reqId, rpc::kErrCancelled, QStringLiteral("Version lookup cancelled.")));
            return;
        }

        if (state->index >= state->snaps.size()) {
            m_activeJobs.remove(job->jobId);
            const qint64 reqId = job->requestId;
            delete job;

            // Return newest-first for timeline UX.
            std::reverse(state->versions.begin(), state->versions.end());
            QJsonArray arr;
            for (const FileVersion &v : state->versions)
                arr.append(v.toJson());
            state->respond(RpcResponse::success(reqId, QJsonObject{
                                                           {"source", state->source},
                                                           {"subpath", state->subpath},
                                                           {"versions", arr},
                                                       }));
            return;
        }

        const SnapshotInfo &snap = state->snaps.at(state->index);
        if (snap.rootObjectId.isEmpty()) {
            state->index++;
            QTimer::singleShot(0, this, *stepFn);
            return;
        }

        const QString dirObj = state->parentSubdir.isEmpty()
                                   ? snap.rootObjectId
                                   : (snap.rootObjectId + '/' + state->parentSubdir);

        auto *proc = new QProcess(this);
        job->process = proc;
        QStringList args = {QStringLiteral("show")};
        args.append(baseKopiaArgs(state->cfg));
        args.append(dirObj);

        connect(proc, &QProcess::finished, this,
                [this, job, state, snap, proc, stepFn](int exitCode, QProcess::ExitStatus exitStatus) {
                    const QByteArray out = proc->readAllStandardOutput();
                    job->process = nullptr;
                    proc->deleteLater();

                    if (!job->cancelled && !m_shuttingDown && exitStatus == QProcess::NormalExit && exitCode == 0) {
                        QString err;
                        const QList<DirEntry> entries = KopiaParser::parseShowDirectory(out, state->parentSubdir, &err);
                        for (const DirEntry &e : entries) {
                            if (e.name == state->fileName) {
                                FileVersion fv;
                                fv.snapshotId = snap.id;
                                fv.rootObjectId = snap.rootObjectId;
                                fv.objectId = e.objectId;
                                fv.snapshotTime = snap.startTime;
                                fv.modTime = e.modTime;
                                fv.sizeBytes = e.sizeBytes;
                                fv.changedFromPrevious = (state->prevObjectId.isEmpty() || state->prevObjectId != e.objectId);
                                fv.pins = snap.pins;
                                state->prevObjectId = e.objectId;
                                state->versions.append(fv);
                                break;
                            }
                        }
                    }

                    state->index++;
                    QTimer::singleShot(0, this, *stepFn);
                });

        connect(proc, &QProcess::errorOccurred, this, [this, job, state, proc, stepFn](QProcess::ProcessError) {
            if (proc->state() == QProcess::NotRunning && job->process == proc) {
                job->process = nullptr;
                proc->deleteLater();
                state->index++;
                QTimer::singleShot(0, this, *stepFn);
            }
        });

        proc->setProgram(QString::fromLatin1(kKopiaBin));
        proc->setArguments(args);
        proc->start(QIODevice::ReadOnly);
    };

    QTimer::singleShot(0, this, *stepFn);
}

void HelperServer::handleSnapshotEstimate(const RpcRequest &req, Responder respond) {
    QString cfgErr;
    const QString cfg = resolveConfigPath(req.params, &cfgErr);
    if (cfg.isEmpty()) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation, cfgErr));
        return;
    }

    const QString sourcePath = req.params.value(QStringLiteral("sourcePath")).toString();
    if (!validate::isValidAbsolutePath(sourcePath)) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid sourcePath for estimate.")));
        return;
    }

    const bool showFiles = req.params.value(QStringLiteral("showFiles")).toBool(false);
    const double uploadSpeed = req.params.value(QStringLiteral("uploadSpeedMbps")).toDouble(0.0);
    if (uploadSpeed < 0.0 || uploadSpeed > 1000000.0) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid uploadSpeedMbps.")));
        return;
    }

    const QString jobId = req.params.value(QStringLiteral("jobId")).toString().isEmpty()
                              ? generateJobId()
                              : req.params.value(QStringLiteral("jobId")).toString();
    if (validate::hasControlChars(jobId)) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid jobId.")));
        return;
    }

    QStringList args = {QStringLiteral("snapshot"), QStringLiteral("estimate"), QStringLiteral("-q")};
    args.append(baseKopiaArgs(cfg));
    if (showFiles)
        args.append(QStringLiteral("--show-files"));
    if (uploadSpeed > 0.0)
        args.append(QStringLiteral("--upload-speed=") + QString::number(uploadSpeed, 'f', 2));
    args.append(sourcePath);

    auto *job = new ActiveJob;
    job->jobId = jobId;
    job->requestId = req.id;
    job->kind = QStringLiteral("estimate");
    job->startedAt = QDateTime::currentDateTimeUtc();
    auto *proc = new QProcess(this);
    job->process = proc;
    m_activeJobs.insert(jobId, job);

    JobProgress startProg;
    startProg.jobId = jobId;
    startProg.kind = job->kind;
    startProg.state = QStringLiteral("running");
    startProg.currentPath = sourcePath;
    startProg.message = QStringLiteral("Estimating snapshot size...");
    startProg.startedAt = job->startedAt;
    sendNotification(QString::fromLatin1(rpc::notifications::kJobProgress), startProg.toJson());

    auto respondPtr = std::make_shared<Responder>(std::move(respond));

    connect(proc, &QProcess::readyReadStandardOutput, this, [job, proc]() {
        job->stdOut.append(proc->readAllStandardOutput());
    });
    connect(proc, &QProcess::readyReadStandardError, this, [job, proc]() {
        job->stdErr.append(proc->readAllStandardError());
    });
    connect(proc, &QProcess::finished, this,
            [this, job, proc, sourcePath, respondPtr](int exitCode, QProcess::ExitStatus exitStatus) {
                job->stdOut.append(proc->readAllStandardOutput());
                job->stdErr.append(proc->readAllStandardError());
                m_activeJobs.remove(job->jobId);
                proc->deleteLater();

                const bool cancelled = job->cancelled;
                const qint64 reqId = job->requestId;
                const QString jId = job->jobId;
                const QDateTime startedAt = job->startedAt;
                const QByteArray out = job->stdOut;
                const QByteArray err = job->stdErr;
                delete job;

                JobProgress fin;
                fin.jobId = jId;
                fin.kind = QStringLiteral("estimate");
                fin.currentPath = sourcePath;
                fin.startedAt = startedAt;

                if (cancelled) {
                    fin.state = QStringLiteral("cancelled");
                    fin.message = QStringLiteral("Estimate cancelled.");
                    sendNotification(QString::fromLatin1(rpc::notifications::kJobFinished), fin.toJson());
                    (*respondPtr)(RpcResponse::failure(reqId, rpc::kErrCancelled, fin.message));
                    return;
                }
                if (exitStatus != QProcess::NormalExit || exitCode != 0) {
                    fin.state = QStringLiteral("failed");
                    fin.message = extractKopiaErrorText(err, out, QStringLiteral("kopia snapshot estimate failed"));
                    sendNotification(QString::fromLatin1(rpc::notifications::kJobFinished), fin.toJson());
                    (*respondPtr)(RpcResponse::failure(reqId, rpc::kErrKopiaFailed, fin.message));
                    return;
                }

                EstimateResult est = KopiaParser::parseEstimateOutput(out, sourcePath);
                if (est.sourcePath.isEmpty())
                    est.sourcePath = sourcePath;
                if (est.rawOutput.isEmpty())
                    est.rawOutput = QString::fromUtf8(out);

                fin.state = QStringLiteral("completed");
                fin.percent = 100.0;
                fin.bytesProcessed = est.includedBytes;
                fin.totalBytes = est.includedBytes;
                fin.filesProcessed = est.includedFiles;
                fin.message = QStringLiteral("Estimate complete.");
                sendNotification(QString::fromLatin1(rpc::notifications::kJobFinished), fin.toJson());
                (*respondPtr)(RpcResponse::success(reqId, est.toJson()));
            });

    connect(proc, &QProcess::errorOccurred, this, [this, job, proc, respondPtr](QProcess::ProcessError) {
        if (proc->state() == QProcess::NotRunning && m_activeJobs.contains(job->jobId)) {
            m_activeJobs.remove(job->jobId);
            const qint64 reqId = job->requestId;
            const QString msg = QStringLiteral("Failed to execute kopia estimate: ") + proc->errorString();
            proc->deleteLater();
            delete job;
            (*respondPtr)(RpcResponse::failure(reqId, rpc::kErrKopiaFailed, msg));
        }
    });

    proc->setProgram(QString::fromLatin1(kKopiaBin));
    proc->setArguments(args);
    proc->start(QIODevice::ReadOnly);
}

RpcResponse HelperServer::handleSnapshotDiff(const RpcRequest &req) {
    QString cfgErr;
    const QString cfg = resolveConfigPath(req.params, &cfgErr);
    if (cfg.isEmpty())
        return RpcResponse::failure(req.id, rpc::kErrValidation, cfgErr);

    const QString snapA = req.params.value(QStringLiteral("snapshotA")).toString();
    const QString snapB = req.params.value(QStringLiteral("snapshotB")).toString();
    if (!validate::isValidObjectId(snapA) || !validate::isValidObjectId(snapB))
        return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid snapshot object ID for diff."));

    const bool statsOnly = req.params.value(QStringLiteral("statsOnly")).toBool(false);

    QStringList args = {QStringLiteral("diff")};
    args.append(baseKopiaArgs(cfg));
    if (statsOnly)
        args.append(QStringLiteral("--stats-only"));
    args.append(snapA);
    args.append(snapB);

    const CommandResult res = runCommandSync(QString::fromLatin1(kKopiaBin), args, 120000);
    if (!res.started || res.timedOut)
        return RpcResponse::failure(req.id, rpc::kErrKopiaFailed, res.errorString);
    if (res.exitStatus != QProcess::NormalExit || res.exitCode != 0) {
        return RpcResponse::failure(req.id, rpc::kErrKopiaFailed,
                                    extractKopiaErrorText(res.stdErr, res.stdOut, QStringLiteral("kopia diff failed")));
    }

    DiffResult diff = KopiaParser::parseDiffOutput(res.stdOut, snapA, snapB);
    if (diff.snapshotA.isEmpty())
        diff.snapshotA = snapA;
    if (diff.snapshotB.isEmpty())
        diff.snapshotB = snapB;
    return RpcResponse::success(req.id, diff.toJson());
}

void HelperServer::handleSnapshotPreview(const RpcRequest &req, Responder respond) {
    QString cfgErr;
    const QString cfg = resolveConfigPath(req.params, &cfgErr);
    if (cfg.isEmpty()) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation, cfgErr));
        return;
    }

    const QString objectId = req.params.value(QStringLiteral("objectId")).toString();
    if (!validate::isValidObjectId(objectId)) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid objectId for preview.")));
        return;
    }

    QString fileName = req.params.value(QStringLiteral("fileName")).toString();
    if (fileName.isEmpty())
        fileName = req.params.value(QStringLiteral("path")).toString();
    if (validate::hasControlChars(fileName)) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid fileName for preview.")));
        return;
    }

    const qint64 expectedSize = req.params.contains(QStringLiteral("expectedSize"))
                                    ? req.params.value(QStringLiteral("expectedSize")).toInteger(-1)
                                    : req.params.value(QStringLiteral("sizeBytes")).toInteger(-1);

    const qint64 requestedMax = req.params.value(QStringLiteral("maxBytes")).toInteger(kMaxPreviewBytes);
    const qint64 textCap = qBound<qint64>(1, requestedMax, kMaxPreviewBytes);
    const qint64 requestedImageMax = req.params.value(QStringLiteral("maxImageBytes")).toInteger(kMaxImagePreviewBytes);
    const qint64 imageCap = qBound<qint64>(1, requestedImageMax, kMaxImagePreviewBytes);

    const QString extMime = mimeFromExtension(fileName);
    const bool extIsImage = isSupportedImageMime(extMime);

    // Avoid wasting cloud S3 egress when an image is already known to exceed the 16 MB cap.
    if (extIsImage && expectedSize > imageCap) {
        const bool isSvg = (extMime == QStringLiteral("image/svg+xml"));
        respond(RpcResponse::success(req.id, QJsonObject{
                                                 {"objectId", objectId},
                                                 {"size", expectedSize},
                                                 {"sizeBytes", expectedSize},
                                                 {"truncated", true},
                                                 {"tooLarge", true},
                                                 {"isImage", true},
                                                 {"isBinary", !isSvg},
                                                 {"mimeType", extMime},
                                                 {"dataUri", QString()},
                                                 {"content", QString()},
                                             }));
        return;
    }

    QStringList args = {QStringLiteral("show")};
    args.append(baseKopiaArgs(cfg));
    args.append(objectId);

    const QString jobId = QStringLiteral("preview-") + generateJobId();
    auto *job = new ActiveJob;
    job->jobId = jobId;
    job->requestId = req.id;
    job->kind = QStringLiteral("preview");
    job->startedAt = QDateTime::currentDateTimeUtc();
    auto *proc = new QProcess(this);
    job->process = proc;
    m_activeJobs.insert(jobId, job);

    struct PreviewState {
        QString objectId;
        QString extMime;
        qint64 expectedSize = -1;
        qint64 textCap = kMaxPreviewBytes;
        qint64 imageCap = kMaxImagePreviewBytes;
        qint64 currentCap = kMaxPreviewBytes;
        bool likelyImage = false;
        bool stoppedEarly = false;
        bool truncated = false;
        bool timedOut = false;
        bool responded = false;
        QByteArray data;
        QByteArray errData;
        QTimer *timeoutTimer = nullptr;
        Responder respond;
    };

    auto state = std::make_shared<PreviewState>();
    state->objectId = objectId;
    state->extMime = extMime;
    state->expectedSize = expectedSize;
    state->textCap = textCap;
    state->imageCap = imageCap;
    state->likelyImage = extIsImage;
    state->currentCap = extIsImage ? imageCap : textCap;
    state->respond = std::move(respond);

    auto stopProcess = [proc]() {
        if (proc->state() != QProcess::NotRunning) {
            proc->terminate();
            QTimer::singleShot(1000, proc, [proc]() {
                if (proc->state() != QProcess::NotRunning)
                    proc->kill();
            });
        }
    };

    auto inspectAndCap = [state, stopProcess]() {
        if (state->stoppedEarly)
            return;
        if (!state->likelyImage && state->data.size() >= 4) {
            const QString magicImg = detectImageMimeFromMagic(state->data, false, state->extMime);
            if (!magicImg.isEmpty()) {
                state->likelyImage = true;
                state->currentCap = state->imageCap;
            }
        }
        // For confirmed non-image binaries (e.g. .mov, .zip, .pdf) stop early at 64 KB
        // to avoid pulling unnecessary bytes from cloud S3 buckets.
        if (!state->likelyImage && state->data.size() >= kNonImageBinaryStopBytes
            && containsNulInSample(state->data)
            && detectImageMimeFromMagic(state->data, false, state->extMime).isEmpty()) {
            state->data.truncate(static_cast<qsizetype>(qMin(state->textCap, kNonImageBinaryStopBytes)));
            state->truncated = true;
            state->stoppedEarly = true;
            stopProcess();
            return;
        }
        if (state->data.size() > state->currentCap) {
            state->data.truncate(static_cast<qsizetype>(state->currentCap));
            state->truncated = true;
            state->stoppedEarly = true;
            stopProcess();
        }
    };

    auto finalize = [this, job, proc, state](bool okExit, const QString &failMsg) {
        if (state->responded)
            return;
        state->responded = true;
        if (state->timeoutTimer) {
            state->timeoutTimer->stop();
            state->timeoutTimer->deleteLater();
            state->timeoutTimer = nullptr;
        }
        m_activeJobs.remove(job->jobId);
        const qint64 reqId = job->requestId;
        const bool cancelled = job->cancelled;
        delete job;
        proc->deleteLater();

        if (cancelled) {
            state->respond(RpcResponse::failure(reqId, rpc::kErrCancelled, QStringLiteral("Preview cancelled.")));
            return;
        }
        if (state->timedOut) {
            state->respond(RpcResponse::failure(reqId, rpc::kErrKopiaFailed,
                                                QStringLiteral("Preview timed out while reading object.")));
            return;
        }
        if (!okExit && !state->stoppedEarly) {
            state->respond(RpcResponse::failure(
                reqId, rpc::kErrKopiaFailed,
                failMsg.isEmpty() ? extractKopiaErrorText(state->errData, {},
                                                          QStringLiteral("kopia show preview failed"))
                                  : failMsg));
            return;
        }

        const bool hasNul = containsNulInSample(state->data);
        const QString magicImageMime = detectImageMimeFromMagic(state->data, true, state->extMime);
        const bool isImage = !magicImageMime.isEmpty()
                             || (state->truncated && isSupportedImageMime(state->extMime));
        const QString mimeType = isImage
                                     ? (!magicImageMime.isEmpty() ? magicImageMime : state->extMime)
                                     : detectNonImageMimeFromMagic(state->data, state->extMime, hasNul);
        const bool isBinary = (mimeType == QStringLiteral("image/svg+xml"))
                                  ? false
                                  : (hasNul || isImage || mimeType == QStringLiteral("application/pdf")
                                     || mimeType == QStringLiteral("application/zip")
                                     || mimeType == QStringLiteral("application/x-executable")
                                     || mimeType.startsWith(QStringLiteral("video/"))
                                     || mimeType.startsWith(QStringLiteral("audio/")));
        const bool tooLarge = isImage && state->truncated;
        const qint64 actualSize = (state->expectedSize >= 0 && state->truncated)
                                      ? state->expectedSize
                                      : static_cast<qint64>(state->data.size());

        QString dataUri;
        QString content;
        QString base64Str;

        if (isImage && !tooLarge) {
            base64Str = QString::fromLatin1(state->data.toBase64());
            dataUri = QStringLiteral("data:%1;base64,%2").arg(mimeType, base64Str);
        } else if (!isImage && !isBinary) {
            const QByteArray textBytes = state->truncated ? trimIncompleteUtf8Tail(state->data) : state->data;
            content = QString::fromUtf8(textBytes);
        }

        QJsonObject resObj{
            {"objectId", state->objectId},
            {"size", actualSize},
            {"sizeBytes", static_cast<qint64>(state->data.size())},
            {"truncated", state->truncated},
            {"tooLarge", tooLarge},
            {"isImage", isImage},
            {"isBinary", isBinary},
            {"mimeType", mimeType},
            {"dataUri", dataUri},
            {"content", content},
        };
        // Include raw base64 for small payloads (<= 512 KB) to preserve backwards compatibility
        // without duplicating multi-MB image dataUri payloads over stdout JSON.
        if (!tooLarge && state->data.size() <= kMaxPreviewBytes) {
            resObj.insert(QStringLiteral("base64"),
                          base64Str.isEmpty() ? QString::fromLatin1(state->data.toBase64()) : base64Str);
        }

        state->respond(RpcResponse::success(reqId, resObj));
    };

    state->timeoutTimer = new QTimer(proc);
    state->timeoutTimer->setSingleShot(true);
    connect(state->timeoutTimer, &QTimer::timeout, proc, [state, stopProcess, finalize]() {
        state->timedOut = true;
        stopProcess();
        finalize(false, QStringLiteral("Preview timed out while reading object."));
    });
    state->timeoutTimer->start(60000);

    connect(proc, &QProcess::readyReadStandardOutput, this, [proc, state, inspectAndCap]() {
        if (state->stoppedEarly) {
            proc->readAllStandardOutput();
            return;
        }
        const qint64 maxAllowed = qMax(state->textCap, state->imageCap) + 1;
        const qint64 needed = maxAllowed - state->data.size();
        if (needed > 0)
            state->data.append(proc->read(needed));
        inspectAndCap();
    });

    connect(proc, &QProcess::readyReadStandardError, this, [proc, state]() {
        if (state->errData.size() < 16384)
            state->errData.append(proc->readAllStandardError());
        else
            proc->readAllStandardError();
    });

    connect(proc, &QProcess::finished, this,
            [proc, state, inspectAndCap, finalize](int exitCode, QProcess::ExitStatus exitStatus) {
                if (!state->stoppedEarly) {
                    const QByteArray rem = proc->readAllStandardOutput();
                    if (!rem.isEmpty()) {
                        state->data.append(rem);
                        inspectAndCap();
                    }
                }
                if (state->errData.size() < 16384)
                    state->errData.append(proc->readAllStandardError());

                const bool ok = (exitStatus == QProcess::NormalExit && exitCode == 0);
                finalize(ok, {});
            });

    connect(proc, &QProcess::errorOccurred, this, [proc, state, finalize](QProcess::ProcessError) {
        if (proc->state() == QProcess::NotRunning && !state->stoppedEarly) {
            finalize(false, QStringLiteral("Failed to start kopia show: ") + proc->errorString());
        }
    });

    proc->setProgram(QString::fromLatin1(kKopiaBin));
    proc->setArguments(args);
    proc->start(QIODevice::ReadOnly);
}

RpcResponse HelperServer::handleContentStats(const RpcRequest &req) {
    QString cfgErr;
    const QString cfg = resolveConfigPath(req.params, &cfgErr);
    if (cfg.isEmpty())
        return RpcResponse::failure(req.id, rpc::kErrValidation, cfgErr);

    QStringList args = {QStringLiteral("content"), QStringLiteral("stats"), QStringLiteral("--raw")};
    args.append(baseKopiaArgs(cfg));

    const CommandResult res = runCommandSync(QString::fromLatin1(kKopiaBin), args, 60000);
    if (!res.started || res.timedOut)
        return RpcResponse::failure(req.id, rpc::kErrKopiaFailed, res.errorString);
    if (res.exitStatus != QProcess::NormalExit || res.exitCode != 0) {
        return RpcResponse::failure(req.id, rpc::kErrKopiaFailed,
                                    extractKopiaErrorText(res.stdErr, res.stdOut,
                                                          QStringLiteral("kopia content stats failed")));
    }

    StorageStats stats;
    KopiaParser::parseContentStats(res.stdOut, &stats);
    QJsonObject obj = stats.toJson();
    obj.insert(QStringLiteral("rawOutput"), QString::fromUtf8(res.stdOut));
    return RpcResponse::success(req.id, obj);
}

RpcResponse HelperServer::handleBlobStats(const RpcRequest &req) {
    QString cfgErr;
    const QString cfg = resolveConfigPath(req.params, &cfgErr);
    if (cfg.isEmpty())
        return RpcResponse::failure(req.id, rpc::kErrValidation, cfgErr);

    QStringList args = {QStringLiteral("blob"), QStringLiteral("stats"), QStringLiteral("--raw")};
    args.append(baseKopiaArgs(cfg));

    const CommandResult res = runCommandSync(QString::fromLatin1(kKopiaBin), args, 60000);
    if (!res.started || res.timedOut)
        return RpcResponse::failure(req.id, rpc::kErrKopiaFailed, res.errorString);
    if (res.exitStatus != QProcess::NormalExit || res.exitCode != 0) {
        return RpcResponse::failure(req.id, rpc::kErrKopiaFailed,
                                    extractKopiaErrorText(res.stdErr, res.stdOut,
                                                          QStringLiteral("kopia blob stats failed")));
    }

    StorageStats stats;
    KopiaParser::parseBlobStats(res.stdOut, &stats);
    QJsonObject obj = stats.toJson();
    obj.insert(QStringLiteral("rawOutput"), QString::fromUtf8(res.stdOut));
    return RpcResponse::success(req.id, obj);
}

RpcResponse HelperServer::handleMaintenanceInfo(const RpcRequest &req) {
    QString cfgErr;
    const QString cfg = resolveConfigPath(req.params, &cfgErr);
    if (cfg.isEmpty())
        return RpcResponse::failure(req.id, rpc::kErrValidation, cfgErr);

    QStringList args = {QStringLiteral("maintenance"), QStringLiteral("info"), QStringLiteral("--json")};
    args.append(baseKopiaArgs(cfg));

    const CommandResult res = runCommandSync(QString::fromLatin1(kKopiaBin), args, 30000);
    if (!res.started || res.timedOut)
        return RpcResponse::failure(req.id, rpc::kErrKopiaFailed, res.errorString);
    if (res.exitStatus != QProcess::NormalExit || res.exitCode != 0) {
        return RpcResponse::failure(req.id, rpc::kErrKopiaFailed,
                                    extractKopiaErrorText(res.stdErr, res.stdOut,
                                                          QStringLiteral("kopia maintenance info failed")));
    }

    QString parseErr;
    const MaintenanceInfo info = KopiaParser::parseMaintenanceInfo(res.stdOut, &parseErr);
    if (!parseErr.isEmpty())
        return RpcResponse::failure(req.id, rpc::kErrKopiaFailed, parseErr);
    return RpcResponse::success(req.id, info.toJson());
}

RpcResponse HelperServer::handlePolicyShow(const RpcRequest &req) {
    QString cfgErr;
    const QString cfg = resolveConfigPath(req.params, &cfgErr);
    if (cfg.isEmpty())
        return RpcResponse::failure(req.id, rpc::kErrValidation, cfgErr);

    const QString target = req.params.value(QStringLiteral("target")).toString(QStringLiteral("global"));
    if (!validate::isValidPolicyTarget(target))
        return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid policy target."));

    const bool isGlobal = (target == QStringLiteral("global") || target == QStringLiteral("(global)"));

    QStringList args = {QStringLiteral("policy"), QStringLiteral("show"), QStringLiteral("--json")};
    args.append(baseKopiaArgs(cfg));
    if (isGlobal)
        args.append(QStringLiteral("--global"));
    else
        args.append(target);

    const CommandResult res = runCommandSync(QString::fromLatin1(kKopiaBin), args, 30000);
    if (!res.started || res.timedOut)
        return RpcResponse::failure(req.id, rpc::kErrKopiaFailed, res.errorString);
    if (res.exitStatus != QProcess::NormalExit || res.exitCode != 0) {
        return RpcResponse::failure(req.id, rpc::kErrKopiaFailed,
                                    extractKopiaErrorText(res.stdErr, res.stdOut,
                                                          QStringLiteral("kopia policy show failed")));
    }

    QString parseErr;
    PolicyConfig policy = KopiaParser::parsePolicyShow(res.stdOut, target, &parseErr);
    if (!parseErr.isEmpty())
        return RpcResponse::failure(req.id, rpc::kErrKopiaFailed, parseErr);
    if (policy.target.isEmpty())
        policy.target = target;
    policy.isGlobal = isGlobal;
    return RpcResponse::success(req.id, policy.toJson());
}

RpcResponse HelperServer::handlePolicyList(const RpcRequest &req) {
    QString cfgErr;
    const QString cfg = resolveConfigPath(req.params, &cfgErr);
    if (cfg.isEmpty())
        return RpcResponse::failure(req.id, rpc::kErrValidation, cfgErr);

    QStringList args = {QStringLiteral("policy"), QStringLiteral("list"), QStringLiteral("--json")};
    args.append(baseKopiaArgs(cfg));

    const CommandResult res = runCommandSync(QString::fromLatin1(kKopiaBin), args, 30000);
    if (!res.started || res.timedOut)
        return RpcResponse::failure(req.id, rpc::kErrKopiaFailed, res.errorString);
    if (res.exitStatus != QProcess::NormalExit || res.exitCode != 0) {
        return RpcResponse::failure(req.id, rpc::kErrKopiaFailed,
                                    extractKopiaErrorText(res.stdErr, res.stdOut,
                                                          QStringLiteral("kopia policy list failed")));
    }

    QString parseErr;
    const QList<PolicyConfig> policies = KopiaParser::parsePolicyList(res.stdOut, &parseErr);
    if (!parseErr.isEmpty())
        return RpcResponse::failure(req.id, rpc::kErrKopiaFailed, parseErr);

    QJsonArray arr;
    for (const PolicyConfig &p : policies)
        arr.append(p.toJson());
    return RpcResponse::success(req.id, QJsonObject{{"policies", arr}});
}

RpcResponse HelperServer::handleFailureLog(const RpcRequest &req) {
    const QString path = req.params.value(QStringLiteral("path"))
                             .toString(QStringLiteral("/var/lib/kopia-backup/last-failure.log"));
    if (!isSafeFailureLogPath(path, m_mode))
        return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Failure log path not allowed."));

    const QFileInfo fi(path);
    if (!fi.exists() || !fi.isFile()) {
        return RpcResponse::success(req.id, QJsonObject{
                                                {"exists", false},
                                                {"path", path},
                                                {"content", QString()},
                                            });
    }

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return RpcResponse::failure(req.id, rpc::kErrInternal,
                                    QStringLiteral("Failed to read failure log: ") + file.errorString());

    const QByteArray raw = file.read(kMaxFailureLogBytes);
    const QString redacted = RestorePlanner::redactSecrets(QString::fromUtf8(raw));
    const DiagnosticIssue issue = SystemdClient::classifyFailure(redacted, fi.lastModified().toUTC());

    return RpcResponse::success(req.id, QJsonObject{
                                            {"exists", true},
                                            {"path", path},
                                            {"modifiedAt", fi.lastModified().toUTC().toString(Qt::ISODateWithMs)},
                                            {"content", redacted},
                                            {"issue", issue.toJson()},
                                        });
}

// ============================================================================
// Mutating / action method handlers
// ============================================================================

void HelperServer::handleBackupStart(const RpcRequest &req, Responder respond) {
    const QString serviceName = req.params.value(QStringLiteral("serviceName")).toString();
    if (!serviceName.isEmpty()) {
        if (!validate::isValidUnitName(serviceName) || !serviceName.endsWith(QStringLiteral(".service"))) {
            respond(RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid systemd service unit name.")));
            return;
        }
        const CommandResult res = runCommandSync(QString::fromLatin1(kSystemctlBin),
                                                 {QStringLiteral("start"), QStringLiteral("--no-block"), serviceName},
                                                 15000);
        if (!res.started || res.timedOut || res.exitStatus != QProcess::NormalExit || res.exitCode != 0) {
            respond(RpcResponse::failure(req.id, rpc::kErrInternal,
                                         extractKopiaErrorText(res.stdErr, res.stdOut,
                                                               QStringLiteral("Failed to start systemd service"))));
            return;
        }
        respond(RpcResponse::success(req.id, QJsonObject{
                                                 {"started", true},
                                                 {"mode", QStringLiteral("systemd")},
                                                 {"serviceName", serviceName},
                                             }));
        return;
    }

    QString cfgErr;
    const QString cfg = resolveConfigPath(req.params, &cfgErr);
    if (cfg.isEmpty()) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation, cfgErr));
        return;
    }

    bool all = req.params.value(QStringLiteral("all")).toBool(false);
    QStringList paths;
    for (const QJsonValue &v : req.params.value(QStringLiteral("paths")).toArray()) {
        const QString p = v.toString();
        if (!validate::isValidAbsolutePath(p)) {
            respond(RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid backup source path: ") + p));
            return;
        }
        paths.append(p);
    }
    if (!all && paths.isEmpty() && !req.params.contains(QStringLiteral("paths")))
        all = true;
    if (!all && paths.isEmpty()) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation,
                                     QStringLiteral("backup.start requires paths, all=true, or serviceName.")));
        return;
    }

    const QString description = req.params.value(QStringLiteral("description")).toString();
    if (validate::hasControlChars(description) || description.size() > 512) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid snapshot description.")));
        return;
    }

    const QString jobId = req.params.value(QStringLiteral("jobId")).toString().isEmpty()
                              ? generateJobId()
                              : req.params.value(QStringLiteral("jobId")).toString();
    if (validate::hasControlChars(jobId)) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid jobId.")));
        return;
    }

    QString lockErr;
    if (!acquireMutationLock(cfg, &lockErr)) {
        respond(RpcResponse::failure(req.id, rpc::kErrBusy, lockErr));
        return;
    }

    QStringList args = {QStringLiteral("snapshot"), QStringLiteral("create"), QStringLiteral("--json")};
    args.append(baseKopiaArgs(cfg));
    if (!description.isEmpty())
        args.append(QStringLiteral("--description=") + description);
    if (all)
        args.append(QStringLiteral("--all"));
    else
        args.append(paths);

    auto *job = new ActiveJob;
    job->jobId = jobId;
    job->requestId = req.id;
    job->kind = QStringLiteral("backup");
    job->holdsMutationLock = true;
    job->startedAt = QDateTime::currentDateTimeUtc();
    auto *proc = new QProcess(this);
    job->process = proc;
    m_activeJobs.insert(jobId, job);

    JobProgress startProg;
    startProg.jobId = jobId;
    startProg.kind = job->kind;
    startProg.state = QStringLiteral("running");
    startProg.currentPath = paths.isEmpty() ? QStringLiteral("all sources") : paths.first();
    startProg.message = QStringLiteral("Starting backup...");
    startProg.startedAt = job->startedAt;
    sendNotification(QString::fromLatin1(rpc::notifications::kJobProgress), startProg.toJson());

    auto respondPtr = std::make_shared<Responder>(std::move(respond));

    connect(proc, &QProcess::readyReadStandardOutput, this, [job, proc]() {
        job->stdOut.append(proc->readAllStandardOutput());
    });

    connect(proc, &QProcess::readyReadStandardError, this, [this, job, proc]() {
        const QByteArray chunk = proc->readAllStandardError();
        job->stdErr.append(chunk);
        job->lineBuf.append(chunk);
        job->lineBuf.replace('\r', '\n');
        for (;;) {
            const qsizetype nl = job->lineBuf.indexOf('\n');
            if (nl < 0)
                break;
            const QString line = QString::fromUtf8(job->lineBuf.left(nl)).trimmed();
            job->lineBuf.remove(0, nl + 1);
            if (line.isEmpty())
                continue;
            JobProgress prog;
            prog.jobId = job->jobId;
            prog.kind = job->kind;
            prog.state = QStringLiteral("running");
            prog.startedAt = job->startedAt;
            if (!KopiaParser::parseBackupProgressLine(line, &prog)) {
                prog.message = RestorePlanner::redactSecrets(line);
            }
            sendNotification(QString::fromLatin1(rpc::notifications::kJobProgress), prog.toJson());
        }
    });

    connect(proc, &QProcess::finished, this, [this, job, proc, respondPtr](int exitCode, QProcess::ExitStatus exitStatus) {
        job->stdOut.append(proc->readAllStandardOutput());
        job->stdErr.append(proc->readAllStandardError());
        m_activeJobs.remove(job->jobId);
        proc->deleteLater();
        if (job->holdsMutationLock)
            releaseMutationLock();

        const bool cancelled = job->cancelled;
        const qint64 reqId = job->requestId;
        const QString jId = job->jobId;
        const QDateTime startedAt = job->startedAt;
        const QByteArray out = job->stdOut;
        const QByteArray err = job->stdErr;
        delete job;

        JobProgress fin;
        fin.jobId = jId;
        fin.kind = QStringLiteral("backup");
        fin.startedAt = startedAt;

        if (cancelled) {
            fin.state = QStringLiteral("cancelled");
            fin.message = QStringLiteral("Backup cancelled.");
            sendNotification(QString::fromLatin1(rpc::notifications::kJobFinished), fin.toJson());
            (*respondPtr)(RpcResponse::failure(reqId, rpc::kErrCancelled, fin.message));
            return;
        }
        if (exitStatus != QProcess::NormalExit || exitCode != 0) {
            fin.state = QStringLiteral("failed");
            fin.message = extractKopiaErrorText(err, out, QStringLiteral("kopia snapshot create failed"));
            sendNotification(QString::fromLatin1(rpc::notifications::kJobFinished), fin.toJson());
            (*respondPtr)(RpcResponse::failure(reqId, rpc::kErrKopiaFailed, fin.message));
            return;
        }

        // Parse JSON snapshot objects emitted on stdout (one object per snapshotted source).
        QJsonArray createdSnapshots;
        const QList<QByteArray> outLines = out.split('\n');
        for (const QByteArray &rawLine : outLines) {
            const QByteArray trimmed = rawLine.trimmed();
            if (!trimmed.startsWith('{'))
                continue;
            const QJsonDocument doc = QJsonDocument::fromJson(trimmed);
            if (doc.isObject()) {
                createdSnapshots.append(doc.object());
            }
        }

        fin.state = QStringLiteral("completed");
        fin.percent = 100.0;
        fin.message = QStringLiteral("Backup completed.");
        sendNotification(QString::fromLatin1(rpc::notifications::kJobFinished), fin.toJson());
        (*respondPtr)(RpcResponse::success(reqId, QJsonObject{
                                                      {"ok", true},
                                                      {"jobId", jId},
                                                      {"snapshots", createdSnapshots},
                                                  }));
    });

    connect(proc, &QProcess::errorOccurred, this, [this, job, proc, respondPtr](QProcess::ProcessError) {
        if (proc->state() == QProcess::NotRunning && m_activeJobs.contains(job->jobId)) {
            m_activeJobs.remove(job->jobId);
            if (job->holdsMutationLock)
                releaseMutationLock();
            const qint64 reqId = job->requestId;
            const QString msg = QStringLiteral("Failed to execute kopia snapshot create: ") + proc->errorString();
            proc->deleteLater();
            delete job;
            (*respondPtr)(RpcResponse::failure(reqId, rpc::kErrKopiaFailed, msg));
        }
    });

    proc->setProgram(QString::fromLatin1(kKopiaBin));
    proc->setArguments(args);
    proc->start(QIODevice::ReadOnly);
}

RpcResponse HelperServer::handleBackupCancel(const RpcRequest &req) {
    const QString serviceName = req.params.value(QStringLiteral("serviceName")).toString();
    if (!serviceName.isEmpty()) {
        if (!validate::isValidUnitName(serviceName) || !serviceName.endsWith(QStringLiteral(".service")))
            return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid service unit name."));
        const CommandResult res = runCommandSync(QString::fromLatin1(kSystemctlBin),
                                                 {QStringLiteral("stop"), serviceName}, 15000);
        if (!res.started || res.timedOut || res.exitStatus != QProcess::NormalExit || res.exitCode != 0) {
            return RpcResponse::failure(req.id, rpc::kErrInternal,
                                        extractKopiaErrorText(res.stdErr, res.stdOut,
                                                              QStringLiteral("Failed to stop systemd service")));
        }
        return RpcResponse::success(req.id, QJsonObject{{"cancelled", true}, {"serviceName", serviceName}});
    }

    const QString jobId = req.params.value(QStringLiteral("jobId")).toString();
    if (validate::hasControlChars(jobId))
        return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid jobId."));

    QStringList cancelledIds;
    for (auto it = m_activeJobs.begin(); it != m_activeJobs.end(); ++it) {
        ActiveJob *job = it.value();
        if (!jobId.isEmpty() && job->jobId != jobId)
            continue;
        job->cancelled = true;
        cancelledIds.append(job->jobId);
        if (job->process && job->process->state() != QProcess::NotRunning) {
            job->process->terminate();
            QProcess *proc = job->process;
            QTimer::singleShot(3000, proc, [proc]() {
                if (proc->state() != QProcess::NotRunning)
                    proc->kill();
            });
        }
    }

    QJsonArray idsArr;
    for (const QString &id : cancelledIds)
        idsArr.append(id);

    return RpcResponse::success(req.id, QJsonObject{
                                            {"cancelled", !cancelledIds.isEmpty()},
                                            {"jobIds", idsArr},
                                        });
}

void HelperServer::handleRestoreRun(const RpcRequest &req, Responder respond) {
    QString cfgErr;
    const QString cfg = resolveConfigPath(req.params, &cfgErr);
    if (cfg.isEmpty()) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation, cfgErr));
        return;
    }

    RestoreOptions opts = RestoreOptions::fromJson(req.params);
    if (!validate::isValidObjectId(opts.objectId)) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid objectId for restore.")));
        return;
    }
    if (!opts.subpath.isEmpty() && !isValidSubpath(opts.subpath)) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid subpath for restore.")));
        return;
    }
    if (opts.destinationPath.isEmpty()) {
        opts.destinationPath = RestorePlanner::defaultRestoreDestination(opts.sourcePath);
    }
    if (!validate::isValidAbsolutePath(opts.destinationPath)) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid destinationPath for restore.")));
        return;
    }
    if (opts.overwriteExisting && !opts.overwriteConfirmed) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation,
                                     QStringLiteral("Overwrite restore requires explicit overwriteConfirmed=true.")));
        return;
    }

    const qint64 availableBytes = queryAvailableBytes(opts.destinationPath);
    const bool runningAsRoot = (::geteuid() == 0);
    const RestorePlan plan = RestorePlanner::buildPlan(opts, availableBytes, runningAsRoot);

    if (!plan.allowed) {
        const QString msg = plan.blockingErrors.isEmpty()
                                ? QStringLiteral("Restore plan blocked by safety check.")
                                : plan.blockingErrors.join(QStringLiteral("; "));
        const bool isSpaceErr = (availableBytes >= 0 && plan.requiredBytes > availableBytes)
                                || msg.contains(QStringLiteral("space"), Qt::CaseInsensitive);
        respond(RpcResponse::failure(req.id, isSpaceErr ? rpc::kErrDiskSpace : rpc::kErrValidation, msg, plan.toJson()));
        return;
    }

    if (plan.kopiaArgs.isEmpty()) {
        respond(RpcResponse::failure(req.id, rpc::kErrInternal, QStringLiteral("Restore planner produced empty arguments.")));
        return;
    }
    for (const QString &arg : plan.kopiaArgs) {
        if (validate::hasControlChars(arg)) {
            respond(RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Restore argument contains control characters.")));
            return;
        }
    }

    const QString dest = plan.resolvedDestination.isEmpty() ? opts.destinationPath : plan.resolvedDestination;
    if (!validate::isValidAbsolutePath(dest)) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid resolved destination path.")));
        return;
    }

    const QString jobId = req.params.value(QStringLiteral("jobId")).toString().isEmpty()
                              ? generateJobId()
                              : req.params.value(QStringLiteral("jobId")).toString();
    if (validate::hasControlChars(jobId)) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid jobId.")));
        return;
    }

    QString lockErr;
    if (!acquireMutationLock(cfg, &lockErr)) {
        respond(RpcResponse::failure(req.id, rpc::kErrBusy, lockErr));
        return;
    }

    // Ensure parent directory exists so kopia restore can create the destination target cleanly.
    const QString parentDir = QFileInfo(dest).path();
    if (!parentDir.isEmpty() && !QFileInfo::exists(parentDir)) {
        if (!QDir().mkpath(parentDir)) {
            releaseMutationLock();
            respond(RpcResponse::failure(req.id, rpc::kErrInternal,
                                         QStringLiteral("Failed to create parent directory: ") + parentDir));
            return;
        }
    }

    QStringList args;
    if (plan.kopiaArgs.first() == QStringLiteral("restore")) {
        args.append(QStringLiteral("restore"));
        args.append(baseKopiaArgs(cfg));
        args.append(plan.kopiaArgs.mid(1));
    } else {
        args.append(QStringLiteral("restore"));
        args.append(baseKopiaArgs(cfg));
        args.append(plan.kopiaArgs);
    }

    auto *job = new ActiveJob;
    job->jobId = jobId;
    job->requestId = req.id;
    job->kind = QStringLiteral("restore");
    job->holdsMutationLock = true;
    job->startedAt = QDateTime::currentDateTimeUtc();
    auto *proc = new QProcess(this);
    job->process = proc;
    m_activeJobs.insert(jobId, job);

    JobProgress startProg;
    startProg.jobId = jobId;
    startProg.kind = job->kind;
    startProg.state = QStringLiteral("running");
    startProg.currentPath = dest;
    startProg.message = QStringLiteral("Restoring snapshot data...");
    startProg.startedAt = job->startedAt;
    sendNotification(QString::fromLatin1(rpc::notifications::kJobProgress), startProg.toJson());

    auto respondPtr = std::make_shared<Responder>(std::move(respond));

    connect(proc, &QProcess::readyReadStandardOutput, this, [job, proc]() {
        job->stdOut.append(proc->readAllStandardOutput());
    });
    connect(proc, &QProcess::readyReadStandardError, this, [this, job, proc, dest]() {
        const QByteArray chunk = proc->readAllStandardError();
        job->stdErr.append(chunk);
        job->lineBuf.append(chunk);
        job->lineBuf.replace('\r', '\n');
        for (;;) {
            const qsizetype nl = job->lineBuf.indexOf('\n');
            if (nl < 0)
                break;
            const QString line = QString::fromUtf8(job->lineBuf.left(nl)).trimmed();
            job->lineBuf.remove(0, nl + 1);
            if (line.isEmpty())
                continue;
            JobProgress prog;
            prog.jobId = job->jobId;
            prog.kind = job->kind;
            prog.state = QStringLiteral("running");
            prog.currentPath = dest;
            prog.message = RestorePlanner::redactSecrets(line);
            prog.startedAt = job->startedAt;
            sendNotification(QString::fromLatin1(rpc::notifications::kJobProgress), prog.toJson());
        }
    });

    connect(proc, &QProcess::finished, this,
            [this, job, proc, dest, plan, runningAsRoot, respondPtr](int exitCode, QProcess::ExitStatus exitStatus) {
                job->stdOut.append(proc->readAllStandardOutput());
                job->stdErr.append(proc->readAllStandardError());
                m_activeJobs.remove(job->jobId);
                proc->deleteLater();
                if (job->holdsMutationLock)
                    releaseMutationLock();

                const bool cancelled = job->cancelled;
                const qint64 reqId = job->requestId;
                const QString jId = job->jobId;
                const QDateTime startedAt = job->startedAt;
                const QByteArray out = job->stdOut;
                const QByteArray err = job->stdErr;
                delete job;

                JobProgress fin;
                fin.jobId = jId;
                fin.kind = QStringLiteral("restore");
                fin.currentPath = dest;
                fin.startedAt = startedAt;

                if (cancelled) {
                    fin.state = QStringLiteral("cancelled");
                    fin.message = QStringLiteral("Restore cancelled.");
                    sendNotification(QString::fromLatin1(rpc::notifications::kJobFinished), fin.toJson());
                    (*respondPtr)(RpcResponse::failure(reqId, rpc::kErrCancelled, fin.message));
                    return;
                }

                if (exitStatus != QProcess::NormalExit || exitCode != 0) {
                    fin.state = QStringLiteral("failed");
                    fin.message = extractKopiaErrorText(err, out, QStringLiteral("kopia restore failed"));
                    sendNotification(QString::fromLatin1(rpc::notifications::kJobFinished), fin.toJson());
                    (*respondPtr)(RpcResponse::failure(reqId, rpc::kErrKopiaFailed, fin.message, plan.toJson()));
                    return;
                }

                // If running as root via pkexec and restoring into a user-owned non-system folder,
                // normalize ownership back to the invoking user so files are immediately usable.
                if (runningAsRoot && plan.normalizeOwnershipToUser) {
                    chownTreeToPkexecUser(dest);
                }

                fin.state = QStringLiteral("completed");
                fin.percent = 100.0;
                fin.message = QStringLiteral("Restore completed.");
                sendNotification(QString::fromLatin1(rpc::notifications::kJobFinished), fin.toJson());
                (*respondPtr)(RpcResponse::success(reqId, QJsonObject{
                                                              {"ok", true},
                                                              {"jobId", jId},
                                                              {"destinationPath", dest},
                                                              {"plan", plan.toJson()},
                                                              {"output", RestorePlanner::redactSecrets(QString::fromUtf8(err + out))},
                                                          }));
            });

    connect(proc, &QProcess::errorOccurred, this, [this, job, proc, respondPtr](QProcess::ProcessError) {
        if (proc->state() == QProcess::NotRunning && m_activeJobs.contains(job->jobId)) {
            m_activeJobs.remove(job->jobId);
            if (job->holdsMutationLock)
                releaseMutationLock();
            const qint64 reqId = job->requestId;
            const QString msg = QStringLiteral("Failed to execute kopia restore: ") + proc->errorString();
            proc->deleteLater();
            delete job;
            (*respondPtr)(RpcResponse::failure(reqId, rpc::kErrKopiaFailed, msg));
        }
    });

    proc->setProgram(QString::fromLatin1(kKopiaBin));
    proc->setArguments(args);
    proc->start(QIODevice::ReadOnly);
}

RpcResponse HelperServer::handleMountStart(const RpcRequest &req) {
    QString cfgErr;
    const QString cfg = resolveConfigPath(req.params, &cfgErr);
    if (cfg.isEmpty())
        return RpcResponse::failure(req.id, rpc::kErrValidation, cfgErr);

    const QString objectId = req.params.value(QStringLiteral("objectId")).toString();
    if (!validate::isValidObjectId(objectId))
        return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid objectId for mount."));

    QString mountPoint = req.params.value(QStringLiteral("mountPoint")).toString();
    if (mountPoint.isEmpty()) {
        QString base = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
        if (base.isEmpty() || !QFileInfo(base).isWritable())
            base = QDir::tempPath();
        mountPoint = QStringLiteral("%1/kairn-mounts/%2").arg(base, generateJobId());
    }
    if (!validate::isValidAbsolutePath(mountPoint))
        return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid mountPoint."));

    if (m_activeMounts.contains(mountPoint))
        return RpcResponse::failure(req.id, rpc::kErrBusy, QStringLiteral("Mount point is already mounted."));

    if (!QDir().mkpath(mountPoint))
        return RpcResponse::failure(req.id, rpc::kErrInternal, QStringLiteral("Failed to create mount point directory."));

    const bool allowOther = req.params.value(QStringLiteral("allowOther")).toBool(false);

    QStringList args = {QStringLiteral("mount")};
    args.append(baseKopiaArgs(cfg));
    if (allowOther && ::geteuid() == 0)
        args.append(QStringLiteral("--fuse-allow-other"));
    args.append(objectId);
    args.append(mountPoint);

    auto *proc = new QProcess(this);
    proc->setProgram(QString::fromLatin1(kKopiaBin));
    proc->setArguments(args);
    proc->start(QIODevice::ReadOnly);
    if (!proc->waitForStarted(10000)) {
        const QString err = proc->errorString();
        delete proc;
        return RpcResponse::failure(req.id, rpc::kErrKopiaFailed, QStringLiteral("Failed to start kopia mount: ") + err);
    }

    // Wait briefly until Kopia reports mounted or fails immediately.
    QByteArray stderrAccum;
    QElapsedTimer waitTimer;
    waitTimer.start();
    bool ready = false;
    while (waitTimer.elapsed() < 5000) {
        if (proc->waitForReadyRead(100)) {
            stderrAccum.append(proc->readAllStandardError());
            stderrAccum.append(proc->readAllStandardOutput());
            if (stderrAccum.contains("Mounted ") || stderrAccum.contains("Press Ctrl-C")) {
                ready = true;
                break;
            }
        }
        if (proc->state() == QProcess::NotRunning)
            break;
    }

    if (proc->state() == QProcess::NotRunning) {
        stderrAccum.append(proc->readAllStandardError());
        const QString msg = extractKopiaErrorText(stderrAccum, proc->readAllStandardOutput(),
                                                  QStringLiteral("kopia mount exited unexpectedly"));
        delete proc;
        return RpcResponse::failure(req.id, rpc::kErrKopiaFailed, msg);
    }

    m_activeMounts.insert(mountPoint, ActiveMount{objectId, mountPoint, proc});
    connect(proc, &QProcess::finished, this, [this, mountPoint, objectId, proc](int, QProcess::ExitStatus) {
        if (m_activeMounts.contains(mountPoint) && m_activeMounts.value(mountPoint).process == proc) {
            m_activeMounts.remove(mountPoint);
            sendNotification(QString::fromLatin1(rpc::notifications::kMountStateChanged),
                             QJsonObject{{"mountPoint", mountPoint}, {"objectId", objectId}, {"mounted", false}});
        }
        proc->deleteLater();
    });

    sendNotification(QString::fromLatin1(rpc::notifications::kMountStateChanged),
                     QJsonObject{{"mountPoint", mountPoint}, {"objectId", objectId}, {"mounted", true}});

    return RpcResponse::success(req.id, QJsonObject{
                                            {"mounted", true},
                                            {"ready", ready},
                                            {"objectId", objectId},
                                            {"mountPoint", mountPoint},
                                        });
}

RpcResponse HelperServer::handleMountStop(const RpcRequest &req) {
    const QString mountPoint = req.params.value(QStringLiteral("mountPoint")).toString();
    if (!validate::isValidAbsolutePath(mountPoint))
        return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid mountPoint."));

    if (!m_activeMounts.contains(mountPoint))
        return RpcResponse::failure(req.id, rpc::kErrNotFound, QStringLiteral("Mount point is not tracked by kairn-helper."));

    const ActiveMount m = m_activeMounts.take(mountPoint);
    const bool unmounted = unmountPath(mountPoint, true);
    if (m.process) {
        m.process->disconnect(this);
        if (m.process->state() != QProcess::NotRunning) {
            m.process->terminate();
            if (!m.process->waitForFinished(3000)) {
                m.process->kill();
                m.process->waitForFinished(1000);
            }
        }
        m.process->deleteLater();
    }

    sendNotification(QString::fromLatin1(rpc::notifications::kMountStateChanged),
                     QJsonObject{{"mountPoint", mountPoint}, {"objectId", m.objectId}, {"mounted", false}});

    return RpcResponse::success(req.id, QJsonObject{{"unmounted", unmounted}, {"mountPoint", mountPoint}});
}

RpcResponse HelperServer::handlePolicySet(const RpcRequest &req) {
    QString cfgErr;
    const QString cfg = resolveConfigPath(req.params, &cfgErr);
    if (cfg.isEmpty())
        return RpcResponse::failure(req.id, rpc::kErrValidation, cfgErr);

    const QString target = req.params.value(QStringLiteral("target")).toString(QStringLiteral("global"));
    if (!validate::isValidPolicyTarget(target))
        return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid policy target."));

    const bool isGlobal = (target == QStringLiteral("global") || target == QStringLiteral("(global)"));

    QStringList policyFlags;
    QString valErr;
    if (!appendRetentionFlag(req.params, QStringLiteral("keepLatest"), QStringLiteral("--keep-latest"), &policyFlags, &valErr)
        || !appendRetentionFlag(req.params, QStringLiteral("keepHourly"), QStringLiteral("--keep-hourly"), &policyFlags, &valErr)
        || !appendRetentionFlag(req.params, QStringLiteral("keepDaily"), QStringLiteral("--keep-daily"), &policyFlags, &valErr)
        || !appendRetentionFlag(req.params, QStringLiteral("keepWeekly"), QStringLiteral("--keep-weekly"), &policyFlags, &valErr)
        || !appendRetentionFlag(req.params, QStringLiteral("keepMonthly"), QStringLiteral("--keep-monthly"), &policyFlags, &valErr)
        || !appendRetentionFlag(req.params, QStringLiteral("keepAnnual"), QStringLiteral("--keep-annual"), &policyFlags, &valErr)) {
        return RpcResponse::failure(req.id, rpc::kErrValidation, valErr);
    }

    // Kopia CLI applies --clear-ignore / --clear-dot-ignore with precedence over --add-* in the
    // same command; run clear flags in a preliminary step when replacing a list with new entries.
    QStringList preClearFlags;

    if (req.params.contains(QStringLiteral("ignoreRules"))) {
        QStringList newRules;
        for (const QJsonValue &v : req.params.value(QStringLiteral("ignoreRules")).toArray()) {
            const QString pat = v.toString();
            if (!isValidIgnorePattern(pat))
                return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid ignore pattern."));
            newRules.append(pat);
        }
        if (newRules.isEmpty()) {
            policyFlags.append(QStringLiteral("--clear-ignore"));
        } else {
            preClearFlags.append(QStringLiteral("--clear-ignore"));
            for (const QString &pat : newRules)
                policyFlags.append(QStringLiteral("--add-ignore=") + pat);
        }
    } else {
        if (req.params.value(QStringLiteral("clearIgnore")).toBool(false))
            preClearFlags.append(QStringLiteral("--clear-ignore"));
        for (const QJsonValue &v : req.params.value(QStringLiteral("addIgnore")).toArray()) {
            const QString pat = v.toString();
            if (!isValidIgnorePattern(pat))
                return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid addIgnore pattern."));
            policyFlags.append(QStringLiteral("--add-ignore=") + pat);
        }
        for (const QJsonValue &v : req.params.value(QStringLiteral("removeIgnore")).toArray()) {
            const QString pat = v.toString();
            if (!isValidIgnorePattern(pat))
                return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid removeIgnore pattern."));
            policyFlags.append(QStringLiteral("--remove-ignore=") + pat);
        }
    }

    if (req.params.contains(QStringLiteral("dotIgnoreFiles"))) {
        QStringList newDotFiles;
        for (const QJsonValue &v : req.params.value(QStringLiteral("dotIgnoreFiles")).toArray()) {
            const QString pat = v.toString();
            if (!isValidIgnorePattern(pat))
                return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid dotIgnoreFiles entry."));
            newDotFiles.append(pat);
        }
        if (newDotFiles.isEmpty()) {
            policyFlags.append(QStringLiteral("--clear-dot-ignore"));
        } else {
            preClearFlags.append(QStringLiteral("--clear-dot-ignore"));
            for (const QString &pat : newDotFiles)
                policyFlags.append(QStringLiteral("--add-dot-ignore=") + pat);
        }
    }

    if (req.params.contains(QStringLiteral("ignoreCacheDirs"))) {
        const QJsonValue v = req.params.value(QStringLiteral("ignoreCacheDirs"));
        if (v.isString() && v.toString() == QStringLiteral("inherit")) {
            policyFlags.append(QStringLiteral("--ignore-cache-dirs=inherit"));
        } else if (v.isBool()) {
            policyFlags.append(QStringLiteral("--ignore-cache-dirs=") + (v.toBool() ? QStringLiteral("true") : QStringLiteral("false")));
        } else {
            return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid ignoreCacheDirs value."));
        }
    }

    if (req.params.contains(QStringLiteral("compressor"))) {
        const QString comp = req.params.value(QStringLiteral("compressor")).toString();
        if (!comp.isEmpty()) {
            if (!isValidCompressor(comp))
                return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid compressor name."));
            policyFlags.append(QStringLiteral("--compression=") + comp);
        }
    }

    if (req.params.contains(QStringLiteral("intervalSeconds"))) {
        const QJsonValue v = req.params.value(QStringLiteral("intervalSeconds"));
        if (v.isDouble()) {
            const int secs = v.toInt(-1);
            if (secs < 0 || secs > 31536000)
                return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid intervalSeconds."));
            if (secs > 0)
                policyFlags.append(QStringLiteral("--snapshot-interval=") + QString::number(secs) + 's');
        } else if (!v.isNull() && !v.isUndefined()) {
            return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid intervalSeconds."));
        }
    }

    if (req.params.contains(QStringLiteral("timesOfDay"))) {
        for (const QJsonValue &v : req.params.value(QStringLiteral("timesOfDay")).toArray()) {
            const QString tod = v.toString();
            if (!isValidTimeOfDay(tod))
                return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid time of day: ") + tod);
            policyFlags.append(QStringLiteral("--snapshot-time=") + tod);
        }
    }

    if (preClearFlags.isEmpty() && policyFlags.isEmpty())
        return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("No policy fields specified."));

    QString lockErr;
    if (!acquireMutationLock(cfg, &lockErr))
        return RpcResponse::failure(req.id, rpc::kErrBusy, lockErr);

    const QString targetArg = isGlobal ? QStringLiteral("--global") : target;

    if (!preClearFlags.isEmpty()) {
        QStringList clearArgs = {QStringLiteral("policy"), QStringLiteral("set")};
        clearArgs.append(baseKopiaArgs(cfg));
        clearArgs.append(preClearFlags);
        clearArgs.append(targetArg);

        const CommandResult clearRes = runCommandSync(QString::fromLatin1(kKopiaBin), clearArgs, 30000);
        if (!clearRes.started || clearRes.timedOut) {
            releaseMutationLock();
            return RpcResponse::failure(req.id, rpc::kErrKopiaFailed, clearRes.errorString);
        }
        if (clearRes.exitStatus != QProcess::NormalExit || clearRes.exitCode != 0) {
            releaseMutationLock();
            return RpcResponse::failure(req.id, rpc::kErrKopiaFailed,
                                        extractKopiaErrorText(clearRes.stdErr, clearRes.stdOut,
                                                              QStringLiteral("kopia policy set (clear) failed")));
        }
    }

    if (!policyFlags.isEmpty()) {
        QStringList args = {QStringLiteral("policy"), QStringLiteral("set")};
        args.append(baseKopiaArgs(cfg));
        args.append(policyFlags);
        args.append(targetArg);

        const CommandResult res = runCommandSync(QString::fromLatin1(kKopiaBin), args, 30000);
        if (!res.started || res.timedOut) {
            releaseMutationLock();
            return RpcResponse::failure(req.id, rpc::kErrKopiaFailed, res.errorString);
        }
        if (res.exitStatus != QProcess::NormalExit || res.exitCode != 0) {
            releaseMutationLock();
            return RpcResponse::failure(req.id, rpc::kErrKopiaFailed,
                                        extractKopiaErrorText(res.stdErr, res.stdOut,
                                                              QStringLiteral("kopia policy set failed")));
        }
    }

    releaseMutationLock();

    // Return refreshed policy so UI/callers observe canonical Kopia state immediately.
    RpcRequest showReq;
    showReq.id = req.id;
    showReq.method = QString::fromLatin1(rpc::methods::kPolicyShow);
    showReq.params = QJsonObject{{"target", target}};
    if (req.params.contains(QStringLiteral("configPath")))
        showReq.params.insert(QStringLiteral("configPath"), req.params.value(QStringLiteral("configPath")));
    return handlePolicyShow(showReq);
}

RpcResponse HelperServer::handleSnapshotPin(const RpcRequest &req) {
    QString cfgErr;
    const QString cfg = resolveConfigPath(req.params, &cfgErr);
    if (cfg.isEmpty())
        return RpcResponse::failure(req.id, rpc::kErrValidation, cfgErr);

    QString manifestId = req.params.value(QStringLiteral("manifestId")).toString();
    if (manifestId.isEmpty())
        manifestId = req.params.value(QStringLiteral("id")).toString();
    if (!validate::isValidManifestId(manifestId))
        return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid manifestId."));

    QStringList addPins;
    QStringList removePins;
    for (const QJsonValue &v : req.params.value(QStringLiteral("add")).toArray())
        addPins.append(v.toString());
    if (req.params.contains(QStringLiteral("addPin")))
        addPins.append(req.params.value(QStringLiteral("addPin")).toString());

    for (const QJsonValue &v : req.params.value(QStringLiteral("remove")).toArray())
        removePins.append(v.toString());
    if (req.params.contains(QStringLiteral("removePin")))
        removePins.append(req.params.value(QStringLiteral("removePin")).toString());

    if (req.params.contains(QStringLiteral("pin"))) {
        const QString p = req.params.value(QStringLiteral("pin")).toString();
        if (req.params.value(QStringLiteral("unpin")).toBool(false))
            removePins.append(p);
        else
            addPins.append(p);
    }

    if (addPins.isEmpty() && removePins.isEmpty())
        return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("snapshot.pin requires add or remove pins."));

    for (const QString &pin : addPins) {
        if (!validate::isValidPinName(pin))
            return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid pin name: ") + pin);
    }
    for (const QString &pin : removePins) {
        if (!validate::isValidPinName(pin))
            return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid pin name: ") + pin);
    }

    QString lockErr;
    if (!acquireMutationLock(cfg, &lockErr))
        return RpcResponse::failure(req.id, rpc::kErrBusy, lockErr);

    QStringList args = {QStringLiteral("snapshot"), QStringLiteral("pin")};
    args.append(baseKopiaArgs(cfg));
    for (const QString &pin : addPins)
        args.append(QStringLiteral("--add=") + pin);
    for (const QString &pin : removePins)
        args.append(QStringLiteral("--remove=") + pin);
    args.append(manifestId);

    const CommandResult res = runCommandSync(QString::fromLatin1(kKopiaBin), args, 30000);
    releaseMutationLock();

    if (!res.started || res.timedOut)
        return RpcResponse::failure(req.id, rpc::kErrKopiaFailed, res.errorString);
    if (res.exitStatus != QProcess::NormalExit || res.exitCode != 0) {
        return RpcResponse::failure(req.id, rpc::kErrKopiaFailed,
                                    extractKopiaErrorText(res.stdErr, res.stdOut,
                                                          QStringLiteral("kopia snapshot pin failed")));
    }

    QJsonArray addedArr;
    for (const QString &p : addPins)
        addedArr.append(p);
    QJsonArray removedArr;
    for (const QString &p : removePins)
        removedArr.append(p);

    return RpcResponse::success(req.id, QJsonObject{
                                            {"ok", true},
                                            {"manifestId", manifestId},
                                            {"added", addedArr},
                                            {"removed", removedArr},
                                        });
}

RpcResponse HelperServer::handleSnapshotDelete(const RpcRequest &req) {
    QString cfgErr;
    const QString cfg = resolveConfigPath(req.params, &cfgErr);
    if (cfg.isEmpty())
        return RpcResponse::failure(req.id, rpc::kErrValidation, cfgErr);

    const QString manifestId = req.params.value(QStringLiteral("manifestId")).toString();
    const QString confirmId = req.params.value(QStringLiteral("confirmManifestId")).toString();
    if (!validate::isValidManifestId(manifestId))
        return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid manifestId."));
    if (confirmId.isEmpty() || confirmId != manifestId) {
        return RpcResponse::failure(req.id, rpc::kErrValidation,
                                    QStringLiteral("snapshot.delete requires confirmManifestId matching manifestId."));
    }

    QString lockErr;
    if (!acquireMutationLock(cfg, &lockErr))
        return RpcResponse::failure(req.id, rpc::kErrBusy, lockErr);

    QStringList args = {QStringLiteral("snapshot"), QStringLiteral("delete"), QStringLiteral("--delete")};
    args.append(baseKopiaArgs(cfg));
    args.append(manifestId);

    const CommandResult res = runCommandSync(QString::fromLatin1(kKopiaBin), args, 60000);
    releaseMutationLock();

    if (!res.started || res.timedOut)
        return RpcResponse::failure(req.id, rpc::kErrKopiaFailed, res.errorString);
    if (res.exitStatus != QProcess::NormalExit || res.exitCode != 0) {
        return RpcResponse::failure(req.id, rpc::kErrKopiaFailed,
                                    extractKopiaErrorText(res.stdErr, res.stdOut,
                                                          QStringLiteral("kopia snapshot delete failed")));
    }

    return RpcResponse::success(req.id, QJsonObject{{"deleted", true}, {"manifestId", manifestId}});
}

void HelperServer::handleMaintenanceRun(const RpcRequest &req, Responder respond) {
    QString cfgErr;
    const QString cfg = resolveConfigPath(req.params, &cfgErr);
    if (cfg.isEmpty()) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation, cfgErr));
        return;
    }

    const bool full = req.params.value(QStringLiteral("full")).toBool(false);
    const QString safety = req.params.value(QStringLiteral("safety")).toString(QStringLiteral("full"));
    if (safety != QStringLiteral("full") && safety != QStringLiteral("none")) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid maintenance safety mode.")));
        return;
    }

    const QString jobId = req.params.value(QStringLiteral("jobId")).toString().isEmpty()
                              ? generateJobId()
                              : req.params.value(QStringLiteral("jobId")).toString();
    if (validate::hasControlChars(jobId)) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid jobId.")));
        return;
    }

    QString lockErr;
    if (!acquireMutationLock(cfg, &lockErr)) {
        respond(RpcResponse::failure(req.id, rpc::kErrBusy, lockErr));
        return;
    }

    QStringList args = {QStringLiteral("maintenance"), QStringLiteral("run"), QStringLiteral("--safety=") + safety};
    args.append(baseKopiaArgs(cfg));
    if (full)
        args.append(QStringLiteral("--full"));

    auto *job = new ActiveJob;
    job->jobId = jobId;
    job->requestId = req.id;
    job->kind = QStringLiteral("maintenance");
    job->holdsMutationLock = true;
    job->startedAt = QDateTime::currentDateTimeUtc();
    auto *proc = new QProcess(this);
    job->process = proc;
    m_activeJobs.insert(jobId, job);

    JobProgress startProg;
    startProg.jobId = jobId;
    startProg.kind = job->kind;
    startProg.state = QStringLiteral("running");
    startProg.message = full ? QStringLiteral("Running full maintenance...") : QStringLiteral("Running quick maintenance...");
    startProg.startedAt = job->startedAt;
    sendNotification(QString::fromLatin1(rpc::notifications::kJobProgress), startProg.toJson());

    auto respondPtr = std::make_shared<Responder>(std::move(respond));

    connect(proc, &QProcess::readyReadStandardOutput, this, [job, proc]() {
        job->stdOut.append(proc->readAllStandardOutput());
    });
    connect(proc, &QProcess::readyReadStandardError, this, [this, job, proc]() {
        const QByteArray chunk = proc->readAllStandardError();
        job->stdErr.append(chunk);
        job->lineBuf.append(chunk);
        job->lineBuf.replace('\r', '\n');
        for (;;) {
            const qsizetype nl = job->lineBuf.indexOf('\n');
            if (nl < 0)
                break;
            const QString line = QString::fromUtf8(job->lineBuf.left(nl)).trimmed();
            job->lineBuf.remove(0, nl + 1);
            if (!line.isEmpty()) {
                JobProgress prog;
                prog.jobId = job->jobId;
                prog.kind = job->kind;
                prog.state = QStringLiteral("running");
                prog.message = RestorePlanner::redactSecrets(line);
                prog.startedAt = job->startedAt;
                sendNotification(QString::fromLatin1(rpc::notifications::kJobProgress), prog.toJson());
            }
        }
    });

    connect(proc, &QProcess::finished, this, [this, job, proc, full, respondPtr](int exitCode, QProcess::ExitStatus exitStatus) {
        job->stdOut.append(proc->readAllStandardOutput());
        job->stdErr.append(proc->readAllStandardError());
        m_activeJobs.remove(job->jobId);
        proc->deleteLater();
        if (job->holdsMutationLock)
            releaseMutationLock();

        const bool cancelled = job->cancelled;
        const qint64 reqId = job->requestId;
        const QString jId = job->jobId;
        const QDateTime startedAt = job->startedAt;
        const QByteArray out = job->stdOut;
        const QByteArray err = job->stdErr;
        delete job;

        JobProgress fin;
        fin.jobId = jId;
        fin.kind = QStringLiteral("maintenance");
        fin.startedAt = startedAt;

        if (cancelled) {
            fin.state = QStringLiteral("cancelled");
            fin.message = QStringLiteral("Maintenance cancelled.");
            sendNotification(QString::fromLatin1(rpc::notifications::kJobFinished), fin.toJson());
            (*respondPtr)(RpcResponse::failure(reqId, rpc::kErrCancelled, fin.message));
            return;
        }
        if (exitStatus != QProcess::NormalExit || exitCode != 0) {
            fin.state = QStringLiteral("failed");
            fin.message = extractKopiaErrorText(err, out, QStringLiteral("kopia maintenance run failed"));
            sendNotification(QString::fromLatin1(rpc::notifications::kJobFinished), fin.toJson());
            (*respondPtr)(RpcResponse::failure(reqId, rpc::kErrKopiaFailed, fin.message));
            return;
        }

        fin.state = QStringLiteral("completed");
        fin.percent = 100.0;
        fin.message = QStringLiteral("Maintenance completed.");
        sendNotification(QString::fromLatin1(rpc::notifications::kJobFinished), fin.toJson());
        (*respondPtr)(RpcResponse::success(reqId, QJsonObject{
                                                      {"ok", true},
                                                      {"jobId", jId},
                                                      {"full", full},
                                                      {"output", RestorePlanner::redactSecrets(QString::fromUtf8(err + out))},
                                                  }));
    });

    connect(proc, &QProcess::errorOccurred, this, [this, job, proc, respondPtr](QProcess::ProcessError) {
        if (proc->state() == QProcess::NotRunning && m_activeJobs.contains(job->jobId)) {
            m_activeJobs.remove(job->jobId);
            if (job->holdsMutationLock)
                releaseMutationLock();
            const qint64 reqId = job->requestId;
            const QString msg = QStringLiteral("Failed to execute kopia maintenance run: ") + proc->errorString();
            proc->deleteLater();
            delete job;
            (*respondPtr)(RpcResponse::failure(reqId, rpc::kErrKopiaFailed, msg));
        }
    });

    proc->setProgram(QString::fromLatin1(kKopiaBin));
    proc->setArguments(args);
    proc->start(QIODevice::ReadOnly);
}

void HelperServer::handleSnapshotVerify(const RpcRequest &req, Responder respond) {
    QString cfgErr;
    const QString cfg = resolveConfigPath(req.params, &cfgErr);
    if (cfg.isEmpty()) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation, cfgErr));
        return;
    }

    // Strict cloud egress guard: default 0% metadata-only unless explicitly confirmed.
    const double verifyPct = req.params.value(QStringLiteral("verifyFilesPercent")).toDouble(0.0);
    const bool confirmDownload = req.params.value(QStringLiteral("confirmFileDownload")).toBool(false);
    if (verifyPct < 0.0 || verifyPct > 100.0) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("verifyFilesPercent must be between 0 and 100.")));
        return;
    }
    if (verifyPct > 0.0 && !confirmDownload) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation,
                                     QStringLiteral("verifyFilesPercent > 0 downloads file contents from storage and requires confirmFileDownload=true.")));
        return;
    }

    const int parallel = qBound(1, req.params.value(QStringLiteral("parallel")).toInt(8), 64);
    const int maxErrors = qBound(0, req.params.value(QStringLiteral("maxErrors")).toInt(0), 10000);

    QStringList sources;
    for (const QJsonValue &v : req.params.value(QStringLiteral("sources")).toArray()) {
        const QString s = v.toString();
        if (!validate::isValidPolicyTarget(s)) {
            respond(RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid verify source: ") + s));
            return;
        }
        sources.append(s);
    }

    QStringList snapshotIds;
    for (const QJsonValue &v : req.params.value(QStringLiteral("snapshotIds")).toArray()) {
        const QString id = v.toString();
        if (!validate::isValidManifestId(id)) {
            respond(RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid verify snapshotId: ") + id));
            return;
        }
        snapshotIds.append(id);
    }

    const QString jobId = req.params.value(QStringLiteral("jobId")).toString().isEmpty()
                              ? generateJobId()
                              : req.params.value(QStringLiteral("jobId")).toString();
    if (validate::hasControlChars(jobId)) {
        respond(RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid jobId.")));
        return;
    }

    QString lockErr;
    if (!acquireMutationLock(cfg, &lockErr)) {
        respond(RpcResponse::failure(req.id, rpc::kErrBusy, lockErr));
        return;
    }

    QStringList args = {
        QStringLiteral("snapshot"),
        QStringLiteral("verify"),
        QStringLiteral("--json"),
        QStringLiteral("--verify-files-percent=") + QString::number(verifyPct, 'f', 2),
        QStringLiteral("--parallel=") + QString::number(parallel),
    };
    args.append(baseKopiaArgs(cfg));
    if (maxErrors > 0)
        args.append(QStringLiteral("--max-errors=") + QString::number(maxErrors));
    for (const QString &src : sources)
        args.append(QStringLiteral("--sources=") + src);
    args.append(snapshotIds);

    auto *job = new ActiveJob;
    job->jobId = jobId;
    job->requestId = req.id;
    job->kind = QStringLiteral("verify");
    job->holdsMutationLock = true;
    job->startedAt = QDateTime::currentDateTimeUtc();
    auto *proc = new QProcess(this);
    job->process = proc;
    m_activeJobs.insert(jobId, job);

    JobProgress startProg;
    startProg.jobId = jobId;
    startProg.kind = job->kind;
    startProg.state = QStringLiteral("running");
    startProg.message = QStringLiteral("Verifying snapshot integrity...");
    startProg.startedAt = job->startedAt;
    sendNotification(QString::fromLatin1(rpc::notifications::kJobProgress), startProg.toJson());

    auto respondPtr = std::make_shared<Responder>(std::move(respond));

    connect(proc, &QProcess::readyReadStandardOutput, this, [this, job, proc]() {
        const QByteArray chunk = proc->readAllStandardOutput();
        job->stdOut.append(chunk);
        job->lineBuf.append(chunk);
        for (;;) {
            const qsizetype nl = job->lineBuf.indexOf('\n');
            if (nl < 0)
                break;
            const QByteArray line = job->lineBuf.left(nl).trimmed();
            job->lineBuf.remove(0, nl + 1);
            if (!line.startsWith('{'))
                continue;
            const QJsonDocument doc = QJsonDocument::fromJson(line);
            if (!doc.isObject())
                continue;
            const QJsonObject obj = doc.object();
            const QJsonObject stats = obj.contains(QStringLiteral("stats")) ? obj.value(QStringLiteral("stats")).toObject() : obj;
            JobProgress prog;
            prog.jobId = job->jobId;
            prog.kind = job->kind;
            prog.state = QStringLiteral("running");
            prog.startedAt = job->startedAt;
            prog.bytesProcessed = stats.value(QStringLiteral("processedBytes")).toInteger();
            prog.totalBytes = stats.value(QStringLiteral("expectedTotalBytes")).toInteger();
            prog.filesProcessed = stats.value(QStringLiteral("processedObjectCount")).toInteger();
            const qint64 expectedObjs = stats.value(QStringLiteral("expectedTotalObjectCount")).toInteger();
            if (expectedObjs > 0)
                prog.percent = qBound(0.0, (100.0 * static_cast<double>(prog.filesProcessed)) / static_cast<double>(expectedObjs), 100.0);
            sendNotification(QString::fromLatin1(rpc::notifications::kJobProgress), prog.toJson());
        }
    });

    connect(proc, &QProcess::readyReadStandardError, this, [job, proc]() {
        job->stdErr.append(proc->readAllStandardError());
    });

    connect(proc, &QProcess::finished, this,
            [this, job, proc, verifyPct, respondPtr](int exitCode, QProcess::ExitStatus exitStatus) {
                job->stdOut.append(proc->readAllStandardOutput());
                job->stdErr.append(proc->readAllStandardError());
                m_activeJobs.remove(job->jobId);
                proc->deleteLater();
                if (job->holdsMutationLock)
                    releaseMutationLock();

                const bool cancelled = job->cancelled;
                const qint64 reqId = job->requestId;
                const QString jId = job->jobId;
                const QDateTime startedAt = job->startedAt;
                const QByteArray out = job->stdOut;
                const QByteArray err = job->stdErr;
                delete job;

                JobProgress fin;
                fin.jobId = jId;
                fin.kind = QStringLiteral("verify");
                fin.startedAt = startedAt;

                if (cancelled) {
                    fin.state = QStringLiteral("cancelled");
                    fin.message = QStringLiteral("Verification cancelled.");
                    sendNotification(QString::fromLatin1(rpc::notifications::kJobFinished), fin.toJson());
                    (*respondPtr)(RpcResponse::failure(reqId, rpc::kErrCancelled, fin.message));
                    return;
                }

                QJsonObject finalStats;
                int errorCount = 0;
                for (const QByteArray &rawLine : out.split('\n')) {
                    const QByteArray trimmed = rawLine.trimmed();
                    if (!trimmed.startsWith('{'))
                        continue;
                    const QJsonDocument doc = QJsonDocument::fromJson(trimmed);
                    if (!doc.isObject())
                        continue;
                    const QJsonObject obj = doc.object();
                    if (obj.contains(QStringLiteral("stats"))) {
                        finalStats = obj.value(QStringLiteral("stats")).toObject();
                        errorCount = obj.value(QStringLiteral("errorCount")).toInt(0);
                    }
                }

                if (exitStatus != QProcess::NormalExit || exitCode != 0) {
                    fin.state = QStringLiteral("failed");
                    fin.message = extractKopiaErrorText(err, out, QStringLiteral("kopia snapshot verify failed"));
                    sendNotification(QString::fromLatin1(rpc::notifications::kJobFinished), fin.toJson());
                    (*respondPtr)(RpcResponse::failure(reqId, rpc::kErrKopiaFailed, fin.message,
                                                       QJsonObject{{"errorCount", errorCount}, {"stats", finalStats}}));
                    return;
                }

                fin.state = QStringLiteral("completed");
                fin.percent = 100.0;
                fin.message = QStringLiteral("Integrity verification complete.");
                sendNotification(QString::fromLatin1(rpc::notifications::kJobFinished), fin.toJson());
                (*respondPtr)(RpcResponse::success(reqId, QJsonObject{
                                                              {"ok", errorCount == 0},
                                                              {"jobId", jId},
                                                              {"verifyFilesPercent", verifyPct},
                                                              {"errorCount", errorCount},
                                                              {"stats", finalStats},
                                                          }));
            });

    connect(proc, &QProcess::errorOccurred, this, [this, job, proc, respondPtr](QProcess::ProcessError) {
        if (proc->state() == QProcess::NotRunning && m_activeJobs.contains(job->jobId)) {
            m_activeJobs.remove(job->jobId);
            if (job->holdsMutationLock)
                releaseMutationLock();
            const qint64 reqId = job->requestId;
            const QString msg = QStringLiteral("Failed to execute kopia snapshot verify: ") + proc->errorString();
            proc->deleteLater();
            delete job;
            (*respondPtr)(RpcResponse::failure(reqId, rpc::kErrKopiaFailed, msg));
        }
    });

    proc->setProgram(QString::fromLatin1(kKopiaBin));
    proc->setArguments(args);
    proc->start(QIODevice::ReadOnly);
}

RpcResponse HelperServer::handleSourcesApply(const RpcRequest &req) {
    QString scriptPath = req.params.value(QStringLiteral("scriptPath")).toString();
    if (scriptPath.isEmpty())
        scriptPath = req.params.value(QStringLiteral("wrapperPath")).toString(QStringLiteral("/usr/local/bin/kopia-backup"));
    if (!validate::isValidAbsolutePath(scriptPath))
        return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid wrapper scriptPath."));
    if (m_mode == Mode::System && QDir::cleanPath(scriptPath) != QStringLiteral("/usr/local/bin/kopia-backup")) {
        return RpcResponse::failure(req.id, rpc::kErrValidation,
                                    QStringLiteral("System mode only permits editing /usr/local/bin/kopia-backup."));
    }

    QStringList localPaths;
    for (const QJsonValue &v : req.params.value(QStringLiteral("localPaths")).toArray()) {
        const QString p = v.toString();
        if (!validate::isValidAbsolutePath(p))
            return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid local path: ") + p);
        localPaths.append(p);
    }

    QStringList synologyPaths;
    for (const QJsonValue &v : req.params.value(QStringLiteral("synologyPaths")).toArray()) {
        const QString p = v.toString();
        if (!isValidSynologyRelativePath(p) && !validate::isValidAbsolutePath(p))
            return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid NAS path: ") + p);
        synologyPaths.append(p);
    }

    QString backupDir = req.params.value(QStringLiteral("backupDir")).toString();
    if (m_mode == Mode::System || backupDir.isEmpty()) {
        backupDir = (m_mode == Mode::System) ? QStringLiteral("/var/lib/kairn/backups")
                                             : (QFileInfo(scriptPath).path() + QStringLiteral("/.kairn-backups"));
    }
    if (!validate::isValidAbsolutePath(backupDir))
        return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid backupDir."));

    QString lockErr;
    if (!acquireMutationLock(scriptPath, &lockErr))
        return RpcResponse::failure(req.id, rpc::kErrBusy, lockErr);

    QString applyErr;
    const bool ok = WrapperConfigEditor::applyAtomically(scriptPath, localPaths, synologyPaths, backupDir, &applyErr);
    releaseMutationLock();

    if (!ok)
        return RpcResponse::failure(req.id, rpc::kErrInternal,
                                    applyErr.isEmpty() ? QStringLiteral("Failed to apply wrapper sources.") : applyErr);

    return RpcResponse::success(req.id, QJsonObject{{"applied", true}, {"scriptPath", scriptPath}});
}

RpcResponse HelperServer::handleScheduleApply(const RpcRequest &req) {
    const QString timerName = req.params.value(QStringLiteral("timerName"))
                                  .toString(QStringLiteral("kopia-backup.timer"));
    if (!validate::isValidUnitName(timerName) || !timerName.endsWith(QStringLiteral(".timer")))
        return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid systemd timer name."));

    const QString onCalendar = req.params.value(QStringLiteral("onCalendar")).toString();
    if (!validate::isValidCalendarExpr(onCalendar))
        return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid OnCalendar expression."));

    const QString randomizedDelay = req.params.value(QStringLiteral("randomizedDelay")).toString(QStringLiteral("15m"));
    if (!isValidDelayExpr(randomizedDelay))
        return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid RandomizedDelaySec expression."));

    const bool persistent = req.params.value(QStringLiteral("persistent")).toBool(true);

    // Security: system mode never accepts arbitrary dropInDirOverride.
    QString dropInOverride;
    if (m_mode == Mode::User) {
        dropInOverride = req.params.value(QStringLiteral("dropInDirOverride")).toString();
        if (!dropInOverride.isEmpty() && !validate::isValidAbsolutePath(dropInOverride))
            return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid dropInDirOverride."));
    }

    QString lockErr;
    if (!acquireMutationLock(timerName, &lockErr))
        return RpcResponse::failure(req.id, rpc::kErrBusy, lockErr);

    QString applyErr;
    const bool ok = SystemdClient::applyTimerDropInAtomically(timerName, onCalendar, randomizedDelay, persistent,
                                                              dropInOverride, &applyErr);
    if (!ok) {
        releaseMutationLock();
        return RpcResponse::failure(req.id, rpc::kErrInternal,
                                    applyErr.isEmpty() ? QStringLiteral("Failed to write systemd timer drop-in.") : applyErr);
    }

    if (dropInOverride.isEmpty()) {
        const CommandResult reload = runCommandSync(QString::fromLatin1(kSystemctlBin),
                                                    {QStringLiteral("daemon-reload")}, 15000);
        if (!reload.started || reload.timedOut || reload.exitStatus != QProcess::NormalExit || reload.exitCode != 0) {
            releaseMutationLock();
            return RpcResponse::failure(req.id, rpc::kErrInternal,
                                        extractKopiaErrorText(reload.stdErr, reload.stdOut,
                                                              QStringLiteral("systemctl daemon-reload failed")));
        }
    }

    releaseMutationLock();
    return RpcResponse::success(req.id, QJsonObject{{"applied", true}, {"timerName", timerName}});
}

RpcResponse HelperServer::handleScheduleSetPaused(const RpcRequest &req) {
    const QString timerName = req.params.value(QStringLiteral("timerName"))
                                  .toString(QStringLiteral("kopia-backup.timer"));
    if (!validate::isValidUnitName(timerName) || !timerName.endsWith(QStringLiteral(".timer")))
        return RpcResponse::failure(req.id, rpc::kErrValidation, QStringLiteral("Invalid systemd timer name."));

    const bool paused = req.params.value(QStringLiteral("paused")).toBool(false);

    QString lockErr;
    if (!acquireMutationLock(timerName, &lockErr))
        return RpcResponse::failure(req.id, rpc::kErrBusy, lockErr);

    const QStringList args = paused
                                 ? QStringList{QStringLiteral("disable"), QStringLiteral("--now"), timerName}
                                 : QStringList{QStringLiteral("enable"), QStringLiteral("--now"), timerName};
    const CommandResult res = runCommandSync(QString::fromLatin1(kSystemctlBin), args, 15000);
    releaseMutationLock();

    if (!res.started || res.timedOut || res.exitStatus != QProcess::NormalExit || res.exitCode != 0) {
        return RpcResponse::failure(req.id, rpc::kErrInternal,
                                    extractKopiaErrorText(res.stdErr, res.stdOut,
                                                          QStringLiteral("Failed to toggle systemd timer")));
    }

    return RpcResponse::success(req.id, QJsonObject{{"timerName", timerName}, {"paused", paused}});
}

} // namespace kairn
