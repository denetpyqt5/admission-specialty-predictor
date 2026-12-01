#include "applicant.h"

#include <QJsonArray>
#include <QSet>
#include <QVariantMap>
#include <QtMath>

namespace {

bool isStateLanguageSubject(const QString &subjectName)
{
    const QString s = subjectName.trimmed().toLower();
    return s == QStringLiteral("русский") || s == QStringLiteral("белорусский");
}

// Позиции 0 и 1 — ЦЭ, позиция 2 — ЦТ
QString examTypeForIndex(int index)
{
    return index < 2 ? QStringLiteral("CE") : QStringLiteral("CT");
}

bool examTypeMatches(const QString &str, int index)
{
    const QString s = str.trimmed().toUpper();
    if (index < 2)
        return s == QStringLiteral("CE") || s == QStringLiteral("ЦЭ");
    return s == QStringLiteral("CT") || s == QStringLiteral("ЦТ");
}

} // namespace

// ==========================================
// Applicant
// ==========================================

Applicant::Applicant(QObject *parent)
    : QObject(parent)
{
}

void Applicant::setFullName(const QString &val)
{
    const QString trimmed = val.trimmed();
    if (m_name == trimmed)
        return;

    m_name = trimmed;
    emit fullNameChanged();
}

void Applicant::setGPA(qreal points)
{
    if (points < 0.0 || points > 10.0) {
        emit errorOccurred(tr("Средний балл аттестата должен находиться в диапазоне от 0.0 до 10.0."));
        return;
    }

    const float value = static_cast<float>(points);
    if (qFuzzyCompare(m_gpa + 1.0f, value + 1.0f))
        return;

    m_gpa = value;
    emit gpaChanged();
}

void Applicant::setPreferredRegion(const QString &val)
{
    const QString trimmed = val.trimmed();
    if (m_region == trimmed)
        return;

    m_region = trimmed;
    emit preferredRegionChanged();
}

void Applicant::setPreferredCity(const QString &val)
{
    const QString trimmed = val.trimmed();
    if (m_city == trimmed)
        return;

    m_city = trimmed;
    emit preferredCityChanged();
}

qint32 Applicant::getGPA100() const
{
    return qRound(m_gpa * 10.0f);
}

void Applicant::setBudget(bool val)
{
    if (m_budget == val)
        return;

    m_budget = val;
    emit budgetChanged();
}

QJsonObject Applicant::toJson() const
{
    QJsonObject obj;
    obj.insert(QStringLiteral("fullName"), m_name);
    // float -> double даёт артефакты вроде 7.300000190734863, поэтому округляем
    obj.insert(QStringLiteral("gpa10"), qRound(m_gpa * 100.0f) / 100.0);
    obj.insert(QStringLiteral("gpa100"), getGPA100());
    obj.insert(QStringLiteral("budgetPriority"), m_budget);
    obj.insert(QStringLiteral("studyForm"), m_budget ? QStringLiteral("budget") : QStringLiteral("paid"));
    return obj;
}

// ==========================================
// CollegeApplicant
// ==========================================

CollegeApplicant::CollegeApplicant(QObject *parent)
    : Applicant(parent)
{
}

void CollegeApplicant::setDirection(const QString &val)
{
    const QString trimmed = val.trimmed();
    if (m_direction == trimmed)
        return;

    m_direction = trimmed;
    emit directionChanged();
    syncInterests();
}

void CollegeApplicant::setProfile(const QString &val)
{
    const QString trimmed = val.trimmed();
    if (m_profile == trimmed)
        return;

    m_profile = trimmed;
    emit profileChanged();
    syncInterests();
}

void CollegeApplicant::setInterests(const QString &val)
{
    const QString trimmed = val.trimmed();
    if (m_interests == trimmed)
        return;

    m_interests = trimmed;
    emit interestsChanged();
}

void CollegeApplicant::syncInterests()
{
    QStringList parts;
    if (!m_direction.isEmpty())
        parts.append(m_direction);
    if (!m_profile.isEmpty())
        parts.append(m_profile);

    setInterests(parts.join(QStringLiteral(", ")));
}

qint32 CollegeApplicant::countTotalScore() const
{
    return getGPA100();
}

qint32 CollegeApplicant::countTotalScore() const
{
    return getGPA100();
}

QJsonObject CollegeApplicant::toJson() const
{
    QJsonObject obj = Applicant::toJson();
    obj.insert(QStringLiteral("type"), QStringLiteral("college"));
    obj.insert(QStringLiteral("direction"), m_direction);
    obj.insert(QStringLiteral("profile"), m_profile);
    obj.insert(QStringLiteral("interests"), m_interests);
    obj.insert(QStringLiteral("regions"), QJsonArray::fromStringList(m_regions));
    obj.insert(QStringLiteral("totalScore"), countTotalScore());
    return obj;
}

// ==========================================
// UniversityApplicant
// ==========================================

UniversityApplicant::UniversityApplicant(QObject *parent)
    : Applicant(parent)
{
}

void UniversityApplicant::setCities(const QStringList &val)
{
    if (m_cities == val)
        return;

    m_cities = val;
    emit citiesChanged();
}

QString UniversityApplicant::validate(const Subject *subjects)
{
    QSet<QString> seen;

    for (int i = 0; i < SubjectCount; ++i) {
        const QString name = subjects[i].m_subject_name.trimmed();

        if (name.isEmpty())
            return tr("У всех экзаменов должен быть выбран предмет.");
        if (subjects[i].m_subject_score < 0 || subjects[i].m_subject_score > 100)
            return tr("Балл по предмету «%1» должен быть от 0 до 100.").arg(name);

        const QString key = name.toLower();
        if (seen.contains(key))
            return tr("Предметы экзаменов не должны повторяться (дублируется «%1»).").arg(name);
        seen.insert(key);
    }

    const bool lang0 = isStateLanguageSubject(subjects[0].m_subject_name);
    const bool lang1 = isStateLanguageSubject(subjects[1].m_subject_name);
    const bool lang2 = isStateLanguageSubject(subjects[2].m_subject_name);

    if (lang2)
        return tr("Русский и белорусский языки сдаются в рамках ЦЭ, а не ЦТ.");
    if (lang0 == lang1)
        return tr("Один из экзаменов ЦЭ должен быть Русский или Белорусский язык, а второй — профильный предмет.");

    return QString();
}

bool UniversityApplicant::setExams(const QVariantList &examList)
{
    if (examList.size() != SubjectCount) {
        emit errorOccurred(tr("Необходимо указать ровно 3 экзамена: 2 ЦЭ и 1 ЦТ."));
        return false;
    }

    Subject parsed[SubjectCount];

    for (int i = 0; i < SubjectCount; ++i) {
        const QVariantMap map = examList.at(i).toMap();
        const QString name = map.value(QStringLiteral("subject")).toString().trimmed();

        if (name.isEmpty()) {
            emit errorOccurred(tr("Выберите все предметы для экзаменов."));
            return false;
        }

        bool scoreOk = false;
        const int score = map.value(QStringLiteral("score")).toInt(&scoreOk);
        if (!scoreOk || score < 0 || score > 100) {
            emit errorOccurred(tr("Балл по предмету «%1» должен быть от 0 до 100.").arg(name));
            return false;
        }

        if (!examTypeMatches(map.value(QStringLiteral("examType")).toString(), i)) {
            emit errorOccurred(tr("Необходимо указать ровно 3 экзамена: 2 ЦЭ и 1 ЦТ."));
            return false;
        }

        parsed[i].m_subject_name = name;
        parsed[i].m_subject_score = score;
    }

    const QString error = validate(parsed);
    if (!error.isEmpty()) {
        emit errorOccurred(error);
        return false;
    }

    for (int i = 0; i < SubjectCount; ++i)
        m_subjects[i] = parsed[i];

    m_examsSet = true;
    emit examsChanged();
    return true;
}

void UniversityApplicant::clearExams()
{
    if (!m_examsSet)
        return;

    for (Subject &s : m_subjects)
        s = Subject();

    m_examsSet = false;
    emit examsChanged();
}

QVariantList UniversityApplicant::exams() const
{
    QVariantList result;
    if (!m_examsSet)
        return result;

    for (int i = 0; i < SubjectCount; ++i) {
        QVariantMap map;
        map.insert(QStringLiteral("subject"), m_subjects[i].m_subject_name);
        map.insert(QStringLiteral("score"), m_subjects[i].m_subject_score);
        map.insert(QStringLiteral("examType"), examTypeForIndex(i));
        result.append(map);
    }
    return result;
}

QString UniversityApplicant::validateExams() const
{
    if (!m_examsSet)
        return tr("Необходимо указать ровно 3 экзамена: 2 ЦЭ и 1 ЦТ.");

    return validate(m_subjects);
}

qint32 UniversityApplicant::countTotalScore() const
{
    qint32 total = getGPA100();
    for (const Subject &s : m_subjects)
        total += s.m_subject_score;
    return total;
}

QJsonObject UniversityApplicant::toJson() const
{
    QJsonObject obj = Applicant::toJson();
    obj.insert(QStringLiteral("type"), QStringLiteral("university"));
    obj.insert(QStringLiteral("cities"), QJsonArray::fromStringList(m_cities));

    QJsonArray examsArray;
    const QVariantList examList = exams();
    for (const QVariant &exam : examList)
        examsArray.append(QJsonObject::fromVariantMap(exam.toMap()));

    obj.insert(QStringLiteral("exams"), examsArray);
    obj.insert(QStringLiteral("totalScore"), countTotalScore());
    return obj;
}
