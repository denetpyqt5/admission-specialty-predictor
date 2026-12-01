#include "admissionmatcher.h"

#include <QSet>
#include <QStringList>
#include <QtGlobal>

namespace {

// Веса критериев (сумма необязательно равна 1: итог нормируется)
constexpr qreal WeightScore    = 0.55;  // итоговый балл против проходного
constexpr qreal WeightSubjects = 0.20;  // совпадение предметов экзаменов (ВУЗ)
constexpr qreal WeightDomain   = 0.15;  // совпадение направления (ССУЗ)
constexpr qreal WeightForm     = 0.10;  // форма обучения
constexpr qreal WeightLocation = 0.15;  // совпадение города / области

// Критерий «балл»: при отношении балла к проходному 0.80 -> 0, при 1.05 и выше -> 1
constexpr qreal RatioZero = 0.80;
constexpr qreal RatioFull = 1.05;

qreal clamp01(qreal v)
{
    return qBound(0.0, v, 1.0);
}

QString normalizeText(const QString &str)
{
    return str.trimmed().toLower().replace(QChar(0x0451), QChar(0x0435)); // ё -> е
}

// Нормализация названий предметов (убирает суффикс « язык», например «Английский язык» -> «английский»)
QString normalizeSubject(const QString &str)
{
    QString s = normalizeText(str);
    if (s.endsWith(QStringLiteral(" язык")))
        s.chop(5);
    return s.trimmed();
}

// Русский и белорусский считаются эквивалентными государственными языками при поступлении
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

// Парсинг числового проходного балла (поддержка числа и строки с точкой/запятой)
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
    // Вхождение учитываем только для достаточно длинных слов, чтобы «it» не совпадало случайно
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

    // 1. Итоговый балл против проходного.
    //    Для ССУЗа сравнивается средний балл в 100-балльной шкале;
    //    если сервис прислал проходной в 10-балльной шкале (<= 10.0), пересчитываем автоматически.
    qreal passing = parseScoreValue(offer.value(QStringLiteral("passingScore")));
    if (college && passing > 0.0 && passing <= 10.0) {
        passing *= 10.0;
    }
    if (passing > 0.0) {
        const qreal ratio = applicant->countTotalScore() / passing;
        acc.add(WeightScore, (ratio - RatioZero) / (RatioFull - RatioZero));
    }

    // 2. Предметы экзаменов (только ВУЗ и только если сервис прислал список).
    //    Русский и белорусский языки засчитываются как взаимозаменяемые.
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

    // 3. Направление / профиль (только ССУЗ и только если сервис прислал domain)
    if (college) {
        const QString domain = normalizeText(offer.value(QStringLiteral("domain")).toString());
        if (!domain.isEmpty()) {
            QStringList candidates;
            if (!college->direction().isEmpty())
                candidates.append(college->direction());
            if (!college->profile().isEmpty())
                candidates.append(college->profile());
            candidates.append(college->interests().split(QLatin1Char(','), Qt::SkipEmptyParts));

            bool found = false;
            for (const QString &part : candidates) {
                if (termsMatch(normalizeText(part), domain)) {
                    found = true;
                    break;
                }
            }
            acc.add(WeightDomain, found ? 1.0 : 0.0);
        }
    }

    // 4. Форма обучения — единая логика через applicant->budget() и для ВУЗа, и для ССУЗа
    if (!offer.value(QStringLiteral("additionalInfo")).toString().trimmed().isEmpty()) {
        const bool wantsBudget = applicant->budget();
        const qreal value = isBudgetOffer(offer) ? 1.0 : (wantsBudget ? 0.4 : 1.0);
        acc.add(WeightForm, value);
    }

    // 5. Место учёбы по выбранным флагам (города для ВУЗа, Минск + области для ССУЗа)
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
