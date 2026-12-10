#include <QCoreApplication>
#include <QDebug>
#include <QEventLoop>
#include <QHash>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QQueue>
#include <QRegularExpression>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QVector>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

static const QString BASE = "https://kudapostupat.by";
static constexpr int kConcurrency = 6;
static constexpr int kMaxRetries = 3;

static QRegularExpression re(const QString &p) {
    return QRegularExpression(p, QRegularExpression::CaseInsensitiveOption
        | QRegularExpression::DotMatchesEverythingOption
        | QRegularExpression::UseUnicodePropertiesOption);
}

static QString fetchOne(QNetworkAccessManager &mgr, const QString &url) {
    for (int attempt = 1; attempt <= kMaxRetries; ++attempt) {
        if (attempt > 1) QThread::msleep(300 * attempt);
        QNetworkRequest req{QUrl(url)};
        req.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (educational project)");
        req.setTransferTimeout(15000);
        QEventLoop loop;
        QNetworkReply *r = mgr.get(req);
        QObject::connect(r, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        loop.exec();
        const auto err = r->error();
        const QString body = QString::fromUtf8(r->readAll());
        r->deleteLater();
        if (err == QNetworkReply::NoError) return body;
        if (err == QNetworkReply::ContentNotFoundError) break;
    }
    return {};
}

static QVector<QPair<QString, QString>> fetchMany(const QStringList &urls) {
    QVector<QPair<QString, QString>> results;
    results.reserve(urls.size());
    if (urls.isEmpty()) return results;

    struct Task {
        QString url;
        int attempt = 1;
    };

    QQueue<Task> queue;
    for (const QString &u : urls) queue.enqueue({u, 1});

    int active = 0;
    QNetworkAccessManager mgr;
    QEventLoop loop;

    auto startNext = [&](auto &self) -> void {
        while (active < kConcurrency && !queue.isEmpty()) {
            const Task task = queue.dequeue();
            ++active;
            QNetworkRequest req{QUrl(task.url)};
            req.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (educational project)");
            req.setTransferTimeout(15000);
            QNetworkReply *r = mgr.get(req);
            QObject::connect(r, &QNetworkReply::finished, r, [&, r, task]() {
                const auto err = r->error();
                const QString body = (err == QNetworkReply::NoError)
                    ? QString::fromUtf8(r->readAll())
                    : QString();
                r->deleteLater();
                --active;

                if (err == QNetworkReply::NoError) {
                    results.append({task.url, body});
                } else if (err != QNetworkReply::ContentNotFoundError && task.attempt < kMaxRetries) {
                    queue.enqueue({task.url, task.attempt + 1});
                } else {
                    qWarning() << "Не удалось загрузить:" << task.url << err;
                    results.append({task.url, QString()});
                }

                if (!queue.isEmpty()) {
                    QTimer::singleShot(80, &loop, [&]() { self(self); });
                } else if (active == 0) {
                    loop.quit();
                }
            });
        }
    };

    startNext(startNext);
    if (active > 0) loop.exec();
    return results;
}

static QString decode(QString s) {
    const QList<QPair<QString, QString>> named = {
        {"&nbsp;", " "}, {"&quot;", "\""}, {"&laquo;", "«"}, {"&raquo;", "»"},
        {"&ndash;", "–"}, {"&mdash;", "—"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&amp;", "&"}};
    for (const auto &e : named) s.replace(e.first, e.second);

    auto codePointToString = [](uint cp) -> QString {
        if (cp == 0 || cp > 0x10FFFF)
            return {};
        const char32_t ucs4 = static_cast<char32_t>(cp);
        return QString::fromUcs4(&ucs4, 1);
    };

    static const auto dec = re(R"~(&#(\d+);)~");
    for (auto m = dec.match(s); m.hasMatch(); m = dec.match(s)) {
        bool ok = false;
        const uint cp = m.captured(1).toUInt(&ok, 10);
        s.replace(m.capturedStart(), m.capturedLength(), ok ? codePointToString(cp) : QString());
    }

    static const auto hex = re(R"~(&#x([0-9a-f]+);)~");
    for (auto m = hex.match(s); m.hasMatch(); m = hex.match(s)) {
        bool ok = false;
        const uint cp = m.captured(1).toUInt(&ok, 16);
        s.replace(m.capturedStart(), m.capturedLength(), ok ? codePointToString(cp) : QString());
    }

    return s;
}

static QString toText(QString h) {
    h.remove(re(R"~(<(script|style)\b.*?</\1>|<!--.*?-->)~"));
    h.replace(re(R"~(\s+)~"), " ");
    h.replace(re(R"~(</t[dh]>)~"), "\t");
    h.replace(re(R"~(<br[^>]*>|</(tr|p|div|li|h\d|table)>)~"), "\n");
    h.remove(re(R"~(<[^>]*>)~"));
    QStringList out;
    for (const QString &line : decode(h).split('\n')) {
        const QString t = line.trimmed();
        if (!t.isEmpty()) out << t;
    }
    return out.join('\n');
}

static QString mainPart(const QString &html) {
    const int from = qMax(0, html.indexOf("<h1"));
    const int to = html.indexOf("носит справочный характер", from);
    return html.mid(from, to < 0 ? -1 : to - from);
}

static QString field(const QString &text, const QString &label) {
    const QStringList lines = text.split('\n');
    for (int i = 0; i < lines.size(); ++i) {
        if (!lines[i].startsWith(label + ":")) continue;
        QString v = lines[i].mid(label.size() + 1).simplified();
        if (v.isEmpty() && i + 1 < lines.size() && !lines[i + 1].contains(':'))
            v = lines[i + 1].simplified();
        return v;
    }
    return {};
}

static bool run(const QString &sql, const QVariantList &args = {}) {
    QSqlQuery q;
    q.prepare(sql);
    for (const QVariant &a : args) q.addBindValue(a);
    if (q.exec()) return true;
    qWarning() << q.lastError().text() << sql;
    return false;
}

static QStringList linkIds(const QString &html, const QString &section) {
    const auto rx = re(R"~(href\s*=\s*["'](?:https?://kudapostupat\.by)?/)~"
                       + section + R"~(/id/(\d+)/?["'])~");
    QStringList ids;
    for (auto it = rx.globalMatch(html); it.hasNext();) ids << it.next().captured(1);
    ids.removeDuplicates();
    return ids;
}

static void parseScores(const QString &html, int program) {
    const auto head = re(R"~(Проходные баллы\s+(\d{4})\s*:.*?<table[^>]*>(.*?)</table>)~");
    const auto tr = re(R"~(<tr[^>]*>(.*?)</tr>)~");
    const auto td = re(R"~(<t[dh][^>]*>(.*?)</t[dh]>)~");

    run("DELETE FROM scores WHERE program_id=?", {program});
    for (auto t = head.globalMatch(html); t.hasNext();) {
        const auto table = t.next();
        const int year = table.captured(1).toInt();
        QStringList columns;
        QString form;
        for (auto r = tr.globalMatch(table.captured(2)); r.hasNext();) {
            QStringList c;
            for (auto d = td.globalMatch(r.next().captured(1)); d.hasNext();)
                c << toText(d.next().captured(1)).simplified();
            if (c.isEmpty()) continue;
            if (c[0].contains("обучение", Qt::CaseInsensitive)) {
                form = c[0].section(' ', 0, 0).toLower();
                if (c.size() > 1 && !c[1].isEmpty()) columns = c;
                continue;
            }
            for (int i = 1; i < c.size() && i < columns.size(); ++i)
                if (!c[i].isEmpty())
                    run("INSERT INTO scores VALUES(?,?,?,?,?,?)",
                        {program, year, form, c[0], columns[i], c[i]});
        }
    }
}

static void saveSpecialityHtml(const QString &id, const QString &html) {
    if (html.isEmpty()) return;
    const QString text = toText(mainPart(html));
    run("INSERT OR REPLACE INTO specialities VALUES(?,?,?)",
        {id.toInt(), text.section('\n', 0, 0), text});
}

static void saveProgramHtml(const QString &id, int institution, const QString &url,
                            const QString &html, QSet<QString> &newSpecs) {
    if (html.isEmpty()) return;
    const QString main = mainPart(html);
    const QString text = toText(main);

    auto exam = [&text](int n) {
        return re(QString::number(n) + R"~(-е профильное испытание\s*[-–—]\s*([^;\t\n]+))~")
            .match(text).captured(1).trimmed();
    };
    const auto extra = re(R"~(Особенности при[её]ма:(.*?)Вся информация)~").match(html);

    run("INSERT OR REPLACE INTO programs VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)",
        {id.toInt(), institution, field(text, "Факультет"), field(text, "Специальность"),
         field(text, "Квалификация"), field(text, "Срок обучения"),
         field(text, "Форма обучения"), field(text, "Бюджет/Платно"),
         field(text, "План приема"), field(text, "Примечания"),
         field(text, "Экзамены"), exam(1), exam(2),
         toText(extra.captured(1)), text, url});

    parseScores(main, id.toInt());
    for (const QString &s : linkIds(main, "speciality")) {
        run("INSERT OR IGNORE INTO program_specialities VALUES(?,?)", {id.toInt(), s.toInt()});
        newSpecs.insert(s);
    }
}

static void parseInstitution(QSqlDatabase &db, QNetworkAccessManager &mgr, const QString &id,
                             const QString &kind, const QString &region,
                             QSet<QString> &seenSpecs) {
    const QString url = BASE + "/zavedenie/id/" + id;
    const QString html = fetchOne(mgr, url);
    if (html.isEmpty()) return;
    const QString main = mainPart(html);
    const QString text = toText(main);
    const QString name = toText(re(R"~(<h1[^>]*>(.*?)</h1>)~").match(main).captured(1));

    QStringList subUrls;
    QList<const char *> subTypes;
    for (const char *type : {"pay", "hostel", "pt"}) {
        if (!html.contains("/zavedenie/id/" + id + "/" + type)) continue;
        subUrls << (url + "/" + type);
        subTypes << type;
    }

    const QStringList programs = linkIds(main, "zavdata");
    qInfo().noquote() << name << "- специальностей:" << programs.size();

    QStringList progUrls;
    progUrls.reserve(programs.size());
    for (const QString &p : programs) progUrls << (BASE + "/zavdata/id/" + p);

    QStringList batchUrls = subUrls + progUrls;
    QHash<QString, QString> fetched;
    fetched.reserve(batchUrls.size());
    for (const auto &pair : fetchMany(batchUrls)) {
        if (!pair.second.isEmpty()) fetched.insert(pair.first, pair.second);
    }

    // Фиксируем каждое учебное заведение в отдельной транзакции,
    // чтобы прогресс не терялся при обрыве соединения.
    db.transaction();

    run("INSERT OR REPLACE INTO institutions VALUES(?,?,?,?,?,?,?,?,?,?,?)",
        {id.toInt(), name, kind, region, field(text, "Адрес"), field(text, "Телефон"),
         field(text, "E-mail"), field(text, "Аббревиатура"), field(text, "Сайт"), text, url});

    for (int i = 0; i < subUrls.size(); ++i) {
        const QString page = fetched.value(subUrls[i]);
        if (!page.isEmpty())
            run("INSERT OR REPLACE INTO pages VALUES(?,?,?)",
                {id.toInt(), subTypes[i], toText(mainPart(page))});
    }

    QSet<QString> candidateSpecs;
    for (const QString &p : programs) {
        const QString purl = BASE + "/zavdata/id/" + p;
        saveProgramHtml(p, id.toInt(), purl, fetched.value(purl), candidateSpecs);
    }

    QStringList specUrls;
    QStringList specIds;
    for (const QString &s : candidateSpecs) {
        if (seenSpecs.contains(s)) continue;
        seenSpecs.insert(s);
        specIds << s;
        specUrls << (BASE + "/speciality/id/" + s);
    }

    if (!specUrls.isEmpty()) {
        QHash<QString, QString> specFetched;
        for (const auto &pair : fetchMany(specUrls)) {
            if (!pair.second.isEmpty()) specFetched.insert(pair.first, pair.second);
        }
        for (int i = 0; i < specIds.size(); ++i) {
            saveSpecialityHtml(specIds[i], specFetched.value(specUrls[i]));
        }
    }

    db.commit();
}

int main(int argc, char *argv[]) {
#ifdef Q_OS_WIN
    SetConsoleOutputCP(1251);
    SetConsoleCP(1251);
#endif
    qputenv("QT_MESSAGE_PATTERN", "%{message}");

    QCoreApplication app(argc, argv);
    QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE");
    db.setDatabaseName("kudapostupat.db");
    if (!db.open()) { qCritical() << "БД не открылась"; return 1; }

    for (const char *sql : {
        "PRAGMA journal_mode = WAL",
        "PRAGMA synchronous = NORMAL",
        "PRAGMA temp_store = MEMORY",
        "CREATE TABLE IF NOT EXISTS institutions(id INTEGER PRIMARY KEY, name TEXT, kind TEXT,"
        " region TEXT, address TEXT, phone TEXT, email TEXT, abbr TEXT, site TEXT,"
        " full_text TEXT, url TEXT)",
        "CREATE TABLE IF NOT EXISTS programs(id INTEGER PRIMARY KEY, institution_id INTEGER,"
        " faculty TEXT, name TEXT, qualification TEXT, duration TEXT, study_form TEXT,"
        " funding TEXT, plan TEXT, notes TEXT, exams TEXT, profile_exam1 TEXT,"
        " profile_exam2 TEXT, admission_features TEXT, full_text TEXT, url TEXT)",
        "CREATE TABLE IF NOT EXISTS scores(program_id INTEGER, year INTEGER, study_form TEXT,"
        " funding TEXT, metric TEXT, value TEXT)",
        "CREATE TABLE IF NOT EXISTS pages(institution_id INTEGER, type TEXT, content TEXT,"
        " PRIMARY KEY(institution_id, type))",
        "CREATE TABLE IF NOT EXISTS specialities(id INTEGER PRIMARY KEY, name TEXT,"
        " description TEXT)",
        "CREATE TABLE IF NOT EXISTS program_specialities(program_id INTEGER,"
        " speciality_id INTEGER, PRIMARY KEY(program_id, speciality_id))",
        "CREATE INDEX IF NOT EXISTS idx_institutions_kind_region ON institutions(kind, region)",
        "CREATE INDEX IF NOT EXISTS idx_programs_institution ON programs(institution_id)",
        "CREATE INDEX IF NOT EXISTS idx_scores_program ON scores(program_id)"})
        if (!run(sql)) return 1;

    const int limit = argc > 1 ? QString(argv[1]).toInt() : 0;
    QSet<QString> seenInsts;
    QSet<QString> seenSpecs;

    // Докачка: пропускаем заведения и специальности, которые уже сохранены в БД
    {
        QSqlQuery q("SELECT id FROM institutions");
        while (q.next()) seenInsts.insert(q.value(0).toString());
    }
    {
        QSqlQuery q("SELECT id FROM specialities");
        while (q.next()) seenSpecs.insert(q.value(0).toString());
    }
    if (!seenInsts.isEmpty()) {
        qInfo() << "Уже в базе заведений:" << seenInsts.size() << "- продолжаем докачку...";
    }

    QNetworkAccessManager listMgr;

    for (const QString kind : {"vuz", "suz", "ptu", "kad"}) {
        for (const QString region : {"brest", "vitebsk", "gomel", "grodno",
                                     "minsk", "minskaya", "mogilev"}) {
            if (kind == "vuz" && region == "minskaya") continue;
            const QString list = fetchOne(listMgr, BASE + "/zavedeniya/" + kind + "/" + region);
            for (const QString &id : linkIds(list, "zavedenie")) {
                if (seenInsts.contains(id)) continue;
                seenInsts.insert(id);
                parseInstitution(db, listMgr, id, kind, region, seenSpecs);
                if (limit > 0 && seenInsts.size() >= limit) {
                    qInfo() << "Готово (лимит), заведений:" << seenInsts.size();
                    return 0;
                }
            }
        }
    }

    db.close();
    qInfo() << "Готово, заведений:" << seenInsts.size();
    return 0;
}
