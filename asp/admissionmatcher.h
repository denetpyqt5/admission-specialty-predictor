#ifndef ADMISSIONMATCHER_H
#define ADMISSIONMATCHER_H

#include "applicant.h"

#include <QObject>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

// Оценка соответствия абитуриента специальности: число от 0 до 1.
// Мера аддитивная: взвешенная сумма частных критериев (каждый в [0, 1]),
// нормированная на сумму весов тех критериев, для которых в предложении есть данные.
class AdmissionMatcher : public QObject
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(qreal showThreshold READ showThreshold CONSTANT)
    Q_PROPERTY(qreal recommendedThreshold READ recommendedThreshold CONSTANT)

public:
    // Специальность показывается, если мера строго больше 75 %,
    // и подсвечивается как рекомендуемая, если строго больше 90 %.
    static constexpr qreal ShowThreshold = 0.75;
    static constexpr qreal RecommendedThreshold = 0.90;

    explicit AdmissionMatcher(QObject *parent = nullptr);

    qreal showThreshold() const { return ShowThreshold; }
    qreal recommendedThreshold() const { return RecommendedThreshold; }

    // offer — элемент ответа сервиса:
    //   passingScore (обязательно для главного критерия), additionalInfo,
    //   subjects (необязательно, список предметов — для ВУЗа),
    //   domain (необязательно, направление — для ССУЗа),
    //   city, region (необязательно, для учёта выбранных флагов городов/регионов).
    Q_INVOKABLE qreal evaluate(Applicant *applicant, const QVariantMap &offer) const;

    Q_INVOKABLE bool isShown(qreal match) const { return match > ShowThreshold; }
    Q_INVOKABLE bool isRecommended(qreal match) const { return match > RecommendedThreshold; }
};

#endif // ADMISSIONMATCHER_H
