#include "sqliterecommendationservice.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QList>
#include <QMetaObject>
#include <QPointer>
#include <QRegularExpression>
#include <QSet>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QStringList>

namespace {

struct ScoreRow
{
    int year = 0;
    QString studyForm;
    QString funding;
    QString metric;
    QString value;
};

QString normalizeText(const QString &str)
{
    return str.trimmed().toLower().replace(QChar(0x0451), QChar(0x0435)); // ё -> е
}

// Соответствие латинских слагов парсера русским названиям регионов
QString regionSlugToRussian(const QString &slug)
{
    const QString s = slug.trimmed().toLower();
    if (s == QStringLiteral("minsk"))    return QStringLiteral("Минск");
    if (s == QStringLiteral("minskaya")) return QStringLiteral("Минская область");
    if (s == QStringLiteral("brest"))    return QStringLiteral("Брестская область");
    if (s == QStringLiteral("vitebsk"))  return QStringLiteral("Витебская область");
    if (s == QStringLiteral("gomel"))    return QStringLiteral("Гомельская область");
    if (s == QStringLiteral("grodno"))   return QStringLiteral("Гродненская область");
    if (s == QStringLiteral("mogilev"))  return QStringLiteral("Могилёвская область");
    return slug;
}

QString regionFallbackCity(const QString &slug)
{
    const QString s = slug.trimmed().toLower();
    if (s == QStringLiteral("minsk"))    return QStringLiteral("Минск");
    if (s == QStringLiteral("brest"))    return QStringLiteral("Брест");
    if (s == QStringLiteral("vitebsk"))  return QStringLiteral("Витебск");
    if (s == QStringLiteral("gomel"))    return QStringLiteral("Гомель");
    if (s == QStringLiteral("grodno"))   return QStringLiteral("Гродно");
    if (s == QStringLiteral("mogilev"))  return QStringLiteral("Могилёв");
    if (s == QStringLiteral("minskaya")) return QStringLiteral("Минская область");
    return slug;
}

// Извлечение города из адреса/названия учреждения (в БД нет отдельного столбца city)
QString extractCity(const QString &address, const QString &instName, const QString &regionSlug)
{
    if (regionSlug.trimmed().toLower() == QStringLiteral("minsk"))
        return QStringLiteral("Минск");

    const QString haystack = normalizeText(address + QLatin1Char(' ') + instName);

    static const QList<QPair<QRegularExpression, QString>> cityPatterns = []() {
        const QList<QPair<QString, QString>> knownCities = {
            { QStringLiteral("марьина горка"), QStringLiteral("Марьина Горка") },
            { QStringLiteral("новополоцк"),    QStringLiteral("Новополоцк") },
            { QStringLiteral("барановичи"),    QStringLiteral("Барановичи") },
            { QStringLiteral("светлогорск"),   QStringLiteral("Светлогорск") },
            { QStringLiteral("солигорск"),     QStringLiteral("Солигорск") },
            { QStringLiteral("молодечно"),     QStringLiteral("Молодечно") },
            { QStringLiteral("бобруйск"),      QStringLiteral("Бобруйск") },
            { QStringLiteral("борисов"),       QStringLiteral("Борисов") },
            { QStringLiteral("могилев"),       QStringLiteral("Могилёв") },
            { QStringLiteral("витебск"),       QStringLiteral("Витебск") },
            { QStringLiteral("гомель"),        QStringLiteral("Гомель") },
            { QStringLiteral("гродно"),        QStringLiteral("Гродно") },
            { QStringLiteral("мозырь"),        QStringLiteral("Мозырь") },
            { QStringLiteral("полоцк"),        QStringLiteral("Полоцк") },
            { QStringLiteral("жлобин"),        QStringLiteral("Жлобин") },
            { QStringLiteral("речица"),        QStringLiteral("Речица") },
            { QStringLiteral("жодино"),        QStringLiteral("Жодино") },
            { QStringLiteral("кобрин"),        QStringLiteral("Кобрин") },
            { QStringLiteral("брест"),         QStringLiteral("Брест") },
            { QStringLiteral("пинск"),         QStringLiteral("Пинск") },
            { QStringLiteral("горки"),         QStringLiteral("Горки") },
            { QStringLiteral("слуцк"),         QStringLiteral("Слуцк") },
            { QStringLiteral("орша"),          QStringLiteral("Орша") },
            { QStringLiteral("лида"),          QStringLiteral("Лида") },
            { QStringLiteral("минск"),         QStringLiteral("Минск") }
        };

        QList<QPair<QRegularExpression, QString>> list;
        list.reserve(knownCities.size());
        for (const auto &entry : knownCities) {
            list.append({
                QRegularExpression(QStringLiteral("(?<![а-я])")
                                   + QRegularExpression::escape(entry.first)
                                   + QStringLiteral("(?![а-я])")),
                entry.second
            });
        }
        return list;
    }();

    for (const auto &entry : cityPatterns) {
        if (entry.first.match(haystack).hasMatch())
            return entry.second;
    }

    return regionFallbackCity(regionSlug);
}

// Извлечение первого числа из текстового значения балла (например, «345», «8,7», «340 (п/п 338)»)
qreal parseNumericScore(const QString &raw)
{
    const QString s = normalizeText(raw);
    if (s.isEmpty() || s == QStringLiteral("-") || s == QStringLiteral("—")
        || s.contains(QStringLiteral("не провод")) || s.contains(QStringLiteral("б/к"))
        || s.contains(QStringLiteral("б/э"))) {
        return 0.0;
    }

    static const QRegularExpression numRx(QStringLiteral("(\\d+(?:[.,]\\d+)?)"));
    const auto match = numRx.match(s);
    if (!match.hasMatch())
        return 0.0;

    QString numStr = match.captured(1);
    numStr.replace(QLatin1Char(','), QLatin1Char('.'));
    bool ok = false;
    const qreal val = numStr.toDouble(&ok);
    return ok ? val : 0.0;
}

// Выбор наиболее актуального проходного балла для программы с учётом формы финансирования
bool selectBestPassingScore(const QList<ScoreRow> &rows,
                            bool isUniversity,
                            bool wantsBudget,
                            const QString &programFunding,
                            qreal &outScore,
                            QString &outAdditionalInfo)
{
    int bestRank = -1;
    qreal bestScore = 0.0;
    QString bestInfo;

    const QString progFundNorm = normalizeText(programFunding);
    const bool progHasBudget = progFundNorm.contains(QStringLiteral("бюджет"))
        || progFundNorm.startsWith(QStringLiteral("б,"))
        || progFundNorm == QStringLiteral("б");
    const bool progHasPaid = progFundNorm.contains(QStringLiteral("платн"))
        || progFundNorm.contains(QStringLiteral("пл."));

    for (const ScoreRow &row : rows) {
        const QString metricNorm = normalizeText(row.metric);
        if (metricNorm.contains(QStringLiteral("конкурс"))
            || metricNorm.contains(QStringLiteral("план"))
            || metricNorm.contains(QStringLiteral("заявлен"))
            || metricNorm.contains(QStringLiteral("мест"))) {
            continue;
        }
        const bool isCityMetric = (metricNorm == QStringLiteral("город"));
        if (!metricNorm.contains(QStringLiteral("проходн"))
            && !metricNorm.contains(QStringLiteral("балл"))
            && !isCityMetric) {
            continue;
        }

        const qreal val = parseNumericScore(row.value);
        if (isUniversity) {
            if (val < 30.0 || val > 400.0)
                continue;
        } else {
            if (val < 1.0 || val > 100.0)
                continue;
        }

        const QString fundNorm = normalizeText(row.funding);
        const bool isBudgetRow = fundNorm.contains(QStringLiteral("бюджет"))
            || (!fundNorm.contains(QStringLiteral("платн")) && progHasBudget);
        const bool isPaidRow = fundNorm.contains(QStringLiteral("платн"))
            || (!isBudgetRow && progHasPaid);

        if (wantsBudget && isPaidRow && !isBudgetRow)
            continue;
        if (!wantsBudget && isBudgetRow && !isPaidRow)
            continue;

        const QString formNorm = normalizeText(row.studyForm);
        const bool isFullTime = formNorm.contains(QStringLiteral("дневн"))
            || formNorm.contains(QStringLiteral("очн"))
            || formNorm.isEmpty();
        const bool isShortOrTarget = fundNorm.contains(QStringLiteral("целев"))
            || fundNorm.contains(QStringLiteral("сокращ"))
            || formNorm.contains(QStringLiteral("сокращ"));
        const bool isHalfPassing = metricNorm.contains(QStringLiteral("полупроходн"));

        int rank = row.year * 100;
        if (!isHalfPassing && !isCityMetric) rank += 45;
        else if (isCityMetric)               rank += 35;
        if (isFullTime)                      rank += 20;
        if (!isShortOrTarget)                rank += 10;

        if (rank > bestRank) {
            bestRank = rank;
            bestScore = val;

            QStringList infoParts;
            if (isBudgetRow)
                infoParts.append(QStringLiteral("бюджет"));
            else if (isPaidRow)
                infoParts.append(QStringLiteral("платно"));

            if (!formNorm.isEmpty())
                infoParts.append(formNorm);

            bestInfo = infoParts.join(QStringLiteral(", "));
        }
    }

    if (bestRank < 0)
        return false;

    outScore = bestScore;
    outAdditionalInfo = bestInfo;
    return true;
}

// Извлечение и нормализация списка экзаменов ВУЗа из полей таблицы programs
QStringList extractUniversitySubjects(const QString &examsText,
                                      const QString &exam1,
                                      const QString &exam2)
{
    const QString combined = normalizeText(
        exam1 + QLatin1Char(' ') + exam2 + QLatin1Char(' ') + examsText);

    QStringList subjects;
    auto addUnique = [&](const QString &canonical) {
        if (!subjects.contains(canonical))
            subjects.append(canonical);
    };

    if (combined.contains(QStringLiteral("математик")))
        addUnique(QStringLiteral("Математика"));
    if (combined.contains(QStringLiteral("физик")))
        addUnique(QStringLiteral("Физика"));
    if (combined.contains(QStringLiteral("хими")))
        addUnique(QStringLiteral("Химия"));
    if (combined.contains(QStringLiteral("биолог")))
        addUnique(QStringLiteral("Биология"));
    if (combined.contains(QStringLiteral("история беларуси"))
        || combined.contains(QStringLiteral("истории беларуси"))) {
        addUnique(QStringLiteral("История Беларуси"));
    }
    if (combined.contains(QStringLiteral("всемирн")))
        addUnique(QStringLiteral("Всемирная история"));
    if (combined.contains(QStringLiteral("географ")))
        addUnique(QStringLiteral("География"));
    if (combined.contains(QStringLiteral("английск"))
        || combined.contains(QStringLiteral("иностранн"))) {
        addUnique(QStringLiteral("Английский"));
    }
    if (combined.contains(QStringLiteral("обществовед")))
        addUnique(QStringLiteral("Обществоведение"));
    if (combined.contains(QStringLiteral("творчеств")))
        addUnique(QStringLiteral("Творчество"));
    if (combined.contains(QStringLiteral("физическая культур"))
        || combined.contains(QStringLiteral("физкультур"))) {
        addUnique(QStringLiteral("Физическая культура"));
    }
    if (combined.contains(QStringLiteral("литератур")))
        addUnique(QStringLiteral("Литература"));

    if (combined.contains(QStringLiteral("русский"))
        || combined.contains(QStringLiteral("белорусский"))
        || combined.contains(QStringLiteral("русск"))
        || combined.contains(QStringLiteral("белорусск"))) {
        addUnique(QStringLiteral("Русский/Белорусский"));
    }

    return subjects;
}

bool isStateLanguage(const QString &normSubject)
{
    return normSubject == QStringLiteral("русский")
        || normSubject == QStringLiteral("белорусский")
        || normSubject == QStringLiteral("русский/белорусский");
}

// Проверка, что все требуемые программой ВУЗа предметы сданы абитуриентом
bool applicantCoversSubjects(const QSet<QString> &applicantSubjects,
                             bool applicantHasStateLang,
                             const QStringList &requiredSubjects)
{
    if (requiredSubjects.isEmpty())
        return false;

    for (const QString &req : requiredSubjects) {
        const QString norm = normalizeText(req);
        if (isStateLanguage(norm)) {
            if (!applicantHasStateLang)
                return false;
        } else if (!applicantSubjects.contains(norm)) {
            return false;
        }
    }
    return true;
}

// Классификация программы колледжа по 9 направлениям из constants.h
QString detectCollegeDomain(const QString &name,
                            const QString &faculty,
                            const QString &qualification)
{
    const QString text = normalizeText(
        name + QLatin1Char(' ') + faculty + QLatin1Char(' ') + qualification);

    struct Rule {
        QString domain;
        QStringList keywords;
    };

    const QList<Rule> rules = {
        { QStringLiteral("IT"), {
            QStringLiteral("программирован"), QStringLiteral("программного обеспечен"),
            QStringLiteral("информацион"), QStringLiteral("кибербезопасн"),
            QStringLiteral("компьютер"), QStringLiteral("вычислительн"),
            QStringLiteral("сетей"), QStringLiteral("сеть"), QStringLiteral("веб-"),
            QStringLiteral("микроэлектрон"), QStringLiteral("телекоммуникац")
        }},
        { QStringLiteral("Медицина"), {
            QStringLiteral("медицин"), QStringLiteral("лечебн"), QStringLiteral("сестринск"),
            QStringLiteral("фармац"), QStringLiteral("стоматолог"), QStringLiteral("фельдшер"),
            QStringLiteral("акушер"), QStringLiteral("зубопротез"), QStringLiteral("диагностик")
        }},
        { QStringLiteral("Юриспруденция"), {
            QStringLiteral("правовед"), QStringLiteral("юридич"), QStringLiteral("юрист"),
            QStringLiteral("документовед"), QStringLiteral("таможен"), QStringLiteral("правов")
        }},
        { QStringLiteral("Экономика"), {
            QStringLiteral("экономик"), QStringLiteral("бухгалтер"), QStringLiteral("банковск"),
            QStringLiteral("маркетинг"), QStringLiteral("финанс"), QStringLiteral("коммерческ"),
            QStringLiteral("торгов"), QStringLiteral("логистик"), QStringLiteral("страхован")
        }},
        { QStringLiteral("Дизайн"), {
            QStringLiteral("дизайн"), QStringLiteral("графическ"), QStringLiteral("художествен"),
            QStringLiteral("интерьер"), QStringLiteral("живопис"), QStringLiteral("скульптур"),
            QStringLiteral("моделирован"), QStringLiteral("парикмахер"), QStringLiteral("фотограф")
        }},
        { QStringLiteral("Педагогика"), {
            QStringLiteral("педагог"), QStringLiteral("дошкольн"), QStringLiteral("начальн образован"),
            QStringLiteral("воспитател"), QStringLiteral("учител"), QStringLiteral("преподавател"),
            QStringLiteral("иностранн язык"), QStringLiteral("лингвист"), QStringLiteral("физическ культур")
        }},
        { QStringLiteral("Строительство и архитектура"), {
            QStringLiteral("строитель"), QStringLiteral("архитектур"), QStringLiteral("геодез"),
            QStringLiteral("промышленн и гражданск"), QStringLiteral("монтаж"),
            QStringLiteral("отделочн"), QStringLiteral("дорожн"), QStringLiteral("сантехн")
        }},
        { QStringLiteral("Туризм и гостеприимство"), {
            QStringLiteral("туризм"), QStringLiteral("турагент"), QStringLiteral("гостинич"),
            QStringLiteral("гостеприим"), QStringLiteral("общественн питан"), QStringLiteral("кулинар"),
            QStringLiteral("повар"), QStringLiteral("кондитер"), QStringLiteral("ресторан"),
            QStringLiteral("экскурсион")
        }},
        { QStringLiteral("Техника"), {
            QStringLiteral("техник"), QStringLiteral("электрон"), QStringLiteral("автоматик"),
            QStringLiteral("машиностроен"), QStringLiteral("автосервис"), QStringLiteral("автомобил"),
            QStringLiteral("мехатрон"), QStringLiteral("механик"), QStringLiteral("электроснабж"),
            QStringLiteral("энергетик"), QStringLiteral("свар"), QStringLiteral("транспорт"),
            QStringLiteral("слесар"), QStringLiteral("токар")
        }}
    };

    for (const Rule &rule : rules) {
        for (const QString &kw : rule.keywords) {
            if (text.contains(kw))
                return rule.domain;
        }
    }

    return QString();
}

} // namespace

SqliteRecommendationService::SqliteRecommendationService(QObject *parent)
    : IRecommendationService(parent)
{
}

SqliteRecommendationService::~SqliteRecommendationService()
{
    if (m_worker) {
        m_worker->wait();
    }
}

QString SqliteRecommendationService::resolveDatabasePath() const
{
    QStringList candidates;

    const QString ep = endpoint().trimmed();
    if (!ep.isEmpty())
        candidates.append(ep);

    const QString appDir = QCoreApplication::applicationDirPath();
    candidates.append(QDir(appDir).filePath(QStringLiteral("kudapostupat.db")));
    candidates.append(QDir::current().filePath(QStringLiteral("kudapostupat.db")));

    QDir probe(appDir);
    for (int i = 0; i < 4; ++i) {
        if (!probe.cdUp())
            break;
        candidates.append(probe.filePath(QStringLiteral("kudapostupat.db")));
    }

    for (const QString &path : candidates) {
        if (QFileInfo::exists(path) && QFileInfo(path).isFile())
            return path;
    }

    return QString();
}

void SqliteRecommendationService::submitRequest(const QJsonObject &request)
{
    if (m_busy) {
        emit errorOccurred(tr("Запрос уже выполняется. Дождитесь завершения."));
        return;
    }

    if (request.isEmpty() || !request.contains(QStringLiteral("type"))) {
        emit errorOccurred(tr("Передан пустой или некорректный JSON-запрос."));
        return;
    }

    const QString dbPath = resolveDatabasePath();
    if (dbPath.isEmpty()) {
        emit errorOccurred(tr("Файл базы данных kudapostupat.db не найден. "
                              "Запустите утилиту parser.exe для загрузки базы или укажите путь в ASP_API_ENDPOINT."));
        return;
    }

    m_busy = true;
    emit busyChanged();

    const QString connName = QStringLiteral("asp_sqlite_req_%1").arg(++m_requestCounter);
    QPointer<SqliteRecommendationService> self(this);

    QThread *worker = QThread::create([self, dbPath, request, connName]() {
        QString errorText;
        const QJsonArray results = queryDatabase(dbPath, request, connName, errorText);

        if (!self)
            return;

        QMetaObject::invokeMethod(self, [self, results, errorText]() {
            if (!self)
                return;

            self->m_busy = false;
            emit self->busyChanged();

            if (!errorText.isEmpty())
                emit self->errorOccurred(errorText);
            else
                emit self->resultsReady(results);
        }, Qt::QueuedConnection);
    });

    m_worker = worker;
    connect(worker, &QThread::finished, this, [this, worker]() {
        if (m_worker == worker)
            m_worker = nullptr;
        worker->deleteLater();
    });

    worker->start();
}

QJsonArray SqliteRecommendationService::queryDatabase(const QString &dbPath,
                                                      const QJsonObject &request,
                                                      const QString &connectionName,
                                                      QString &outError)
{
    QJsonArray results;

    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        db.setDatabaseName(dbPath);

        if (!db.open()) {
            outError = tr("Не удалось открыть базу данных: %1").arg(db.lastError().text());
        } else {
            const QString type = request.value(QStringLiteral("type")).toString();
            const bool isUniversity = (type == QStringLiteral("university"));
            const bool isCollege = (type == QStringLiteral("college"));

            if (!isUniversity && !isCollege) {
                outError = tr("Неизвестный тип абитуриента в запросе: %1").arg(type);
            } else {
                const bool wantsBudget = request.value(QStringLiteral("budgetPriority")).toBool(true);
                const QString kindClause = isUniversity
                    ? QStringLiteral("i.kind = 'vuz'")
                    : QStringLiteral("i.kind IN ('suz', 'ptu')");

                QHash<int, QList<ScoreRow>> scoresByProgram;
                QSqlQuery scoresQuery(db);
                const QString scoresSql =
                    QStringLiteral("SELECT s.program_id, s.year, s.study_form, s.funding, s.metric, s.value "
                                   "FROM scores s "
                                   "JOIN programs p ON p.id = s.program_id "
                                   "JOIN institutions i ON i.id = p.institution_id "
                                   "WHERE ") + kindClause;

                if (!scoresQuery.exec(scoresSql)) {
                    outError = tr("Ошибка чтения таблицы scores: %1").arg(scoresQuery.lastError().text());
                } else {
                    while (scoresQuery.next()) {
                        ScoreRow row;
                        const int progId = scoresQuery.value(0).toInt();
                        row.year      = scoresQuery.value(1).toInt();
                        row.studyForm = scoresQuery.value(2).toString();
                        row.funding   = scoresQuery.value(3).toString();
                        row.metric    = scoresQuery.value(4).toString();
                        row.value     = scoresQuery.value(5).toString();
                        scoresByProgram[progId].append(row);
                    }

                    QSet<QString> selectedCities;
                    QSet<QString> selectedRegions;
                    QSet<QString> applicantSubjects;
                    bool applicantHasStateLang = false;

                    if (isUniversity) {
                        const QJsonArray citiesArr = request.value(QStringLiteral("cities")).toArray();
                        for (const QJsonValue &v : citiesArr) {
                            const QString c = normalizeText(v.toString());
                            if (!c.isEmpty())
                                selectedCities.insert(c);
                        }

                        const QJsonArray examsArr = request.value(QStringLiteral("exams")).toArray();
                        for (const QJsonValue &v : examsArr) {
                            const QString subj = normalizeText(
                                v.toObject().value(QStringLiteral("subject")).toString());
                            if (!subj.isEmpty()) {
                                applicantSubjects.insert(subj);
                                if (isStateLanguage(subj))
                                    applicantHasStateLang = true;
                            }
                        }
                    } else {
                        const QJsonArray regionsArr = request.value(QStringLiteral("regions")).toArray();
                        for (const QJsonValue &v : regionsArr) {
                            const QString r = normalizeText(v.toString());
                            if (!r.isEmpty())
                                selectedRegions.insert(r);
                        }
                    }

                    const QString wantedDirection = normalizeText(
                        request.value(QStringLiteral("direction")).toString());
                    const QString wantedProfile = normalizeText(
                        request.value(QStringLiteral("profile")).toString());

                    QSqlQuery progQuery(db);
                    const QString progSql =
                        QStringLiteral("SELECT p.id, p.name, p.faculty, p.qualification, "
                                       "p.study_form, p.funding, p.exams, p.profile_exam1, p.profile_exam2, "
                                       "i.name, i.abbr, i.region, i.address "
                                       "FROM programs p "
                                       "JOIN institutions i ON i.id = p.institution_id "
                                       "WHERE ") + kindClause;

                    if (!progQuery.exec(progSql)) {
                        outError = tr("Ошибка чтения таблицы programs: %1").arg(progQuery.lastError().text());
                    } else {
                        int regionMatchedCollegePrograms = 0;

                        while (progQuery.next()) {
                            const int progId          = progQuery.value(0).toInt();
                            const QString progName    = progQuery.value(1).toString().trimmed();
                            const QString faculty     = progQuery.value(2).toString().trimmed();
                            const QString qual        = progQuery.value(3).toString().trimmed();
                            const QString progFunding = progQuery.value(5).toString();
                            const QString examsText   = progQuery.value(6).toString();
                            const QString exam1       = progQuery.value(7).toString();
                            const QString exam2       = progQuery.value(8).toString();
                            const QString instName    = progQuery.value(9).toString().trimmed();
                            const QString instAbbr    = progQuery.value(10).toString().trimmed();
                            const QString regionSlug  = progQuery.value(11).toString();
                            const QString address     = progQuery.value(12).toString();

                            if (progName.isEmpty() || instName.isEmpty())
                                continue;

                            const QString regionRu = regionSlugToRussian(regionSlug);
                            const QString cityRu   = extractCity(address, instName, regionSlug);

                            if (isUniversity) {
                                if (!selectedCities.isEmpty()
                                    && !selectedCities.contains(normalizeText(cityRu))) {
                                    continue;
                                }
                            } else {
                                if (!selectedRegions.isEmpty()
                                    && !selectedRegions.contains(normalizeText(regionRu))
                                    && !selectedRegions.contains(normalizeText(cityRu))) {
                                    continue;
                                }
                                ++regionMatchedCollegePrograms;
                            }

                            qreal passingScore = 0.0;
                            QString additionalInfo;
                            const QList<ScoreRow> &progScores = scoresByProgram.value(progId);
                            if (!selectBestPassingScore(progScores, isUniversity, wantsBudget,
                                                        progFunding, passingScore, additionalInfo)) {
                                continue;
                            }

                            QJsonObject offer;
                            const QString displayInst = (!instAbbr.isEmpty()
                                && !instName.contains(instAbbr, Qt::CaseInsensitive))
                                    ? QStringLiteral("%1 — %2").arg(instAbbr, instName)
                                    : instName;

                            offer.insert(QStringLiteral("institutionName"), displayInst);
                            offer.insert(QStringLiteral("specialty"),
                                         faculty.isEmpty()
                                             ? progName
                                             : QStringLiteral("%1 (%2)").arg(progName, faculty));
                            offer.insert(QStringLiteral("city"), cityRu);
                            offer.insert(QStringLiteral("region"), regionRu);
                            offer.insert(QStringLiteral("passingScore"), passingScore);
                            offer.insert(QStringLiteral("additionalInfo"), additionalInfo);

                            if (isUniversity) {
                                const QStringList requiredSubjects =
                                    extractUniversitySubjects(examsText, exam1, exam2);
                                if (!applicantCoversSubjects(applicantSubjects,
                                                             applicantHasStateLang,
                                                             requiredSubjects)) {
                                    continue;
                                }
                                offer.insert(QStringLiteral("subjects"),
                                             QJsonArray::fromStringList(requiredSubjects));
                            } else {
                                const QString domain = detectCollegeDomain(progName, faculty, qual);
                                const QString fullDesc = normalizeText(
                                    progName + QLatin1Char(' ') + faculty + QLatin1Char(' ') + qual);

                                if (!wantedDirection.isEmpty()) {
                                    const bool dirMatch = (normalizeText(domain) == wantedDirection)
                                        || (wantedDirection.size() >= 4 && fullDesc.contains(wantedDirection))
                                        || (!wantedProfile.isEmpty() && wantedProfile.size() >= 4
                                            && fullDesc.contains(wantedProfile));
                                    if (!dirMatch)
                                        continue;
                                }
                                offer.insert(QStringLiteral("domain"),
                                             domain.isEmpty() ? progName : domain);
                            }

                            results.append(offer);
                        }

                        if (isCollege && results.isEmpty() && !selectedRegions.isEmpty()
                            && regionMatchedCollegePrograms == 0) {
                            outError = tr("В локальной базе kudapostupat.db ещё нет колледжей для выбранных регионов. "
                                          "Запустите parser.exe до полного завершения, чтобы докачать остальные области.");
                        }
                    }
                }
            }
            db.close();
        }
    }

    QSqlDatabase::removeDatabase(connectionName);
    return results;
}
