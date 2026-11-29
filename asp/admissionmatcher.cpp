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

// Критерий «балл»: при отношении балла к проходному 0.80 → 0, при 1.05 и выше → 1
constexpr qreal RatioZero = 0.80;
constexpr qreal RatioFull = 1.05;

qreal clamp01(qreal v)
{
    return qBound(0.0, v, 1.0);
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
    //    Для ССУЗа сравнивается средний балл в 100-балльной шкале.
    const qreal passing = offer.value(QStringLiteral("passingScore")).toDouble();
    if (passing > 0.0) {
        const qreal ratio = applicant->countTotalScore() / passing;
        acc.add(WeightScore, (ratio - RatioZero) / (RatioFull - RatioZero));
    }

    // 2. Предметы экзаменов (только ВУЗ и только если сервис прислал список)
    if (university) {
        const QStringList required = offer.value(QStringLiteral("subjects")).toStringList();
        if (!required.isEmpty()) {
            QSet<QString> have;
            const QVariantList exams = university->exams();
            for (const QVariant &exam : exams)
                have.insert(exam.toMap().value(QStringLiteral("subject")).toString().trimmed().toLower());

            int matched = 0;
            for (const QString &subject : required) {
                if (have.contains(subject.trimmed().toLower()))
                    ++matched;
            }
            acc.add(WeightSubjects, static_cast<qreal>(matched) / required.size());
        }
    }

    // 3. Направление (только ССУЗ и только если сервис прислал domain)
    if (college) {
        const QString domain = offer.value(QStringLiteral("domain")).toString().trimmed().toLower();
        if (!domain.isEmpty()) {
            bool found = false;
            const QStringList parts = college->interests().split(QLatin1Char(','), Qt::SkipEmptyParts);
            for (const QString &part : parts) {
                if (termsMatch(part.trimmed().toLower(), domain)) {
                    found = true;
                    break;
                }
            }
            acc.add(WeightDomain, found ? 1.0 : 0.0);
        }
    }

    // 4. Форма обучения. ВУЗ: по выбору абитуриента (budget). ССУЗ: по тому, что выбрано в интересах.
    if (!offer.value(QStringLiteral("additionalInfo")).toString().trimmed().isEmpty()) {
        const bool wantsBudget = university
                                     ? university->budget()
                                     : (college && college->interests().toLower().contains(QStringLiteral("бюджет")));

        const qreal value = isBudgetOffer(offer) ? 1.0 : (wantsBudget ? 0.4 : 1.0);
        acc.add(WeightForm, value);
    }

    // 5. Место учёбы: учитывается, только если абитуриент выбрал область/город
    //    и в предложении есть соответствующие данные.
    const QString wantRegion  = applicant->preferredRegion().trimmed().toLower();
    const QString wantCity    = applicant->preferredCity().trimmed().toLower();
    const QString offerRegion = offer.value(QStringLiteral("region")).toString().trimmed().toLower();
    const QString offerCity   = offer.value(QStringLiteral("city")).toString().trimmed().toLower();

    if (!wantCity.isEmpty() && !offerCity.isEmpty()) {
        // тот же город — 1, другой город той же области — 0.5, иначе 0
        const bool sameRegion = !wantRegion.isEmpty() && wantRegion == offerRegion;
        acc.add(WeightLocation, wantCity == offerCity ? 1.0 : (sameRegion ? 0.5 : 0.0));
    } else if (!wantRegion.isEmpty() && !offerRegion.isEmpty()) {
        acc.add(WeightLocation, wantRegion == offerRegion ? 1.0 : 0.0);
    }

    if (acc.totalWeight <= 0.0)
        return 0.0;

    return acc.weighted / acc.totalWeight;
}
