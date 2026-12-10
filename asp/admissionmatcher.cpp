#include "admissionmatcher.h"

#include <QSet>
#include <QStringList>
#include <QtGlobal>

namespace {

// Веса критериев (сумма необязательно равна 1: итог нормируется)
constexpr qreal WeightScore    = 0.55;  // итоговый балл против проходного
constexpr qreal WeightSubjects = 0.20;  // совпадение предметов экзаменов (ВУЗ)
constexpr qreal WeightDomain   = 0.15;  // совпадение направления/профиля (ССУЗ)
constexpr qreal WeightForm     = 0.10;  // форма обучения
constexpr qreal WeightLocation = 0.15;  // совпадение города / области

qreal clamp01(qreal v)
{
    return qBound(0.0, v, 1.0);
}

QString normalizeText(const QString &str)
{
    return str.trimmed().toLower().replace(QChar(0x0451), QChar(0x0435)); // ё -> е
}

QString normalizeSubject(const QString &str)
{
    QString s = normalizeText(str);
    if (s.endsWith(QStringLiteral(" язык")))
        s.chop(5);
    s = s.trimmed();
    if (s == QStringLiteral("иностранный"))
        return QStringLiteral("английский");
    return s;
}

bool isStateLanguageSubject(const QString &normalized)
{
    if (normalized == QStringLiteral("русский")
        || normalized == QStringLiteral("белорусский")
        || normalized == QStringLiteral("государственный")
        || normalized == QStringLiteral("русский/белорусский")
        || normalized == QStringLiteral("белорусский/русский")
        || normalized == QStringLiteral("рус/бел")
        || normalized == QStringLiteral("бел/рус")) {
        return true;
    }
    return normalized.contains(QStringLiteral("рус"))
        && normalized.contains(QStringLiteral("бел"));
}

qreal parseScoreValue(const QVariant &val)
{
    bool ok = false;
    qreal num = val.toDouble(&ok);
    if (ok)
        return num;

    QString str = val.toString().trimmed();
    str.replace(QLatin1Char(','), QLatin1Char('.'));
    num = str.toDouble(&ok);
    return ok ? num : 0.0;
}

bool isBudgetOffer(const QVariantMap &offer)
{
    const QString info = offer.value(QStringLiteral("additionalInfo")).toString().toLower();
    return info.contains(QStringLiteral("бюджет")) || info.contains(QStringLiteral("budget"));
}

bool termsMatch(const QString &a, const QString &b)
{
    if (a.isEmpty() || b.isEmpty())
        return false;
    if (a == b)
        return true;
    return (a.size() >= 4 && b.contains(a)) || (b.size() >= 4 && a.contains(b));
}

struct Accumulator
{
    qreal weighted = 0.0;
    qreal totalWeight = 0.0;

    void add(qreal weight, qreal value)
    {
        weighted += weight * clamp01(value);
        totalWeight += weight;
    }
};

} // namespace

AdmissionMatcher::AdmissionMatcher(QObject *parent)
    : QObject(parent)
{
}

qreal AdmissionMatcher::evaluate(Applicant *applicant, const QVariantMap &offer) const
{
    if (!applicant)
        return 0.0;

    const auto *university = qobject_cast<const UniversityApplicant *>(applicant);
    const auto *college = qobject_cast<const CollegeApplicant *>(applicant);

    Accumulator acc;

    // 1. Итоговый балл против проходного:
    //    - ratio < 1.0: плавное снижение от 0.82 до 0.0 (при ratio <= 0.75)
    //    - ratio 1.00..1.12 (комфортный запас): 0.82..1.00
    //    - ratio > 1.12 (проходной заметно ниже уровня абитуриента): плавное снижение до 0.72
    qreal passing = parseScoreValue(offer.value(QStringLiteral("passingScore")));
    if (college && passing > 0.0 && passing <= 10.0) {
        passing *= 10.0;
    }
    if (passing > 0.0) {
        const qreal ratio = applicant->countTotalScore() / passing;
        qreal scoreVal = 0.0;
        if (ratio < 1.0) {
            scoreVal = clamp01((ratio - 0.75) / 0.25) * 0.82;
        } else if (ratio <= 1.12) {
            scoreVal = 0.82 + ((ratio - 1.0) / 0.12) * 0.18;
        } else {
            scoreVal = qMax(0.72, 1.0 - (ratio - 1.12) * 0.40);
        }
        acc.add(WeightScore, scoreVal);
    }

    // 2. Предметы экзаменов (только ВУЗ)
    if (university) {
        const QStringList required = offer.value(QStringLiteral("subjects")).toStringList();
        if (!required.isEmpty()) {
            QSet<QString> have;
            bool hasStateLanguage = false;

            const QVariantList exams = university->exams();
            for (const QVariant &exam : exams) {
                const QString subj = normalizeSubject(
                    exam.toMap().value(QStringLiteral("subject")).toString());
                have.insert(subj);
                if (isStateLanguageSubject(subj))
                    hasStateLanguage = true;
            }

            int matched = 0;
            for (const QString &subject : required) {
                const QString req = normalizeSubject(subject);
                if (isStateLanguageSubject(req)) {
                    if (hasStateLanguage)
                        ++matched;
                } else if (have.contains(req)) {
                    ++matched;
                }
            }
            acc.add(WeightSubjects, static_cast<qreal>(matched) / required.size());
        }
    }

    // 3. Направление и профиль (только ССУЗ)
    if (college) {
        const QString domain = normalizeText(offer.value(QStringLiteral("domain")).toString());
        const QString spec   = normalizeText(offer.value(QStringLiteral("specialty")).toString());
        if (!domain.isEmpty()) {
            const QString wantDir  = normalizeText(college->direction());
            const QString wantProf = normalizeText(college->profile());

            const bool profileMatched = !wantProf.isEmpty()
                && (termsMatch(wantProf, spec) || termsMatch(wantProf, domain));
            const bool dirMatched = !wantDir.isEmpty() && termsMatch(wantDir, domain);

            const qreal domVal = profileMatched ? 1.0 : (dirMatched ? 0.80 : 0.0);
            acc.add(WeightDomain, domVal);
        }
    }

    // 4. Форма обучения
    if (!offer.value(QStringLiteral("additionalInfo")).toString().trimmed().isEmpty()) {
        const bool wantsBudget = applicant->budget();
        const qreal value = isBudgetOffer(offer) ? 1.0 : (wantsBudget ? 0.4 : 1.0);
        acc.add(WeightForm, value);
    }

    // 5. Место учёбы по выбранным флагам
    const QString offerCity   = normalizeText(offer.value(QStringLiteral("city")).toString());
    const QString offerRegion = normalizeText(offer.value(QStringLiteral("region")).toString());

    if (university) {
        const QStringList selectedCities = university->cities();
        if (!selectedCities.isEmpty() && !offerCity.isEmpty()) {
            bool matched = false;
            for (const QString &city : selectedCities) {
                if (normalizeText(city) == offerCity) {
                    matched = true;
                    break;
                }
            }
            acc.add(WeightLocation, matched ? 1.0 : 0.0);
        }
    } else if (college) {
        const QStringList selectedRegions = college->regions();
        if (!selectedRegions.isEmpty() && (!offerRegion.isEmpty() || !offerCity.isEmpty())) {
            bool matched = false;
            for (const QString &region : selectedRegions) {
                const QString norm = normalizeText(region);
                if ((!offerRegion.isEmpty() && norm == offerRegion)
                    || (!offerCity.isEmpty() && norm == offerCity)) {
                    matched = true;
                    break;
                }
            }
            acc.add(WeightLocation, matched ? 1.0 : 0.0);
        }
    }

    if (acc.totalWeight <= 0.0)
        return 0.0;

    return acc.weighted / acc.totalWeight;
}
