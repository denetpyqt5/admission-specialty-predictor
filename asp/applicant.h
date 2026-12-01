#ifndef APPLICANT_H
#define APPLICANT_H

#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

// Абстрактный базовый класс абитуриента
class Applicant : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Applicant is an abstract base class")

    Q_PROPERTY(QString fullName READ getFullName WRITE setFullName NOTIFY fullNameChanged)
    Q_PROPERTY(qreal gpa READ getGPA WRITE setGPA NOTIFY gpaChanged)
    Q_PROPERTY(bool budget READ budget WRITE setBudget NOTIFY budgetChanged)

public:
    explicit Applicant(QObject *parent = nullptr);
    ~Applicant() override = default;

    QString getFullName() const { return m_name; }
    void setFullName(const QString &val);

    // Средний балл аттестата (10-балльная шкала: 0.0–10.0)
    qreal getGPA() const { return m_gpa; }
    void setGPA(qreal points);

    // Средний балл в 100-балльной шкале
    qint32 getGPA100() const;

    // Желаемая форма обучения: true — бюджет, false — платно
    bool budget() const { return m_budget; }
    void setBudget(bool val);

    Q_INVOKABLE virtual qint32 countTotalScore() const = 0;
    Q_INVOKABLE virtual QJsonObject toJson() const;

signals:
    void fullNameChanged();
    void gpaChanged();
    void budgetChanged();
    void errorOccurred(const QString &errorMessage);

protected:
    QString m_name;
    float m_gpa = 0.0f;
    bool m_budget = true;
};

// Поступающий в ССУЗ (колледж)
class CollegeApplicant : public Applicant
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QString direction READ direction WRITE setDirection NOTIFY directionChanged)
    Q_PROPERTY(QString profile READ profile WRITE setProfile NOTIFY profileChanged)
    Q_PROPERTY(QString interests READ interests WRITE setInterests NOTIFY interestsChanged)
    Q_PROPERTY(QStringList regions READ regions WRITE setRegions NOTIFY regionsChanged)

public:
    explicit CollegeApplicant(QObject *parent = nullptr);

    QString direction() const { return m_direction; }
    void setDirection(const QString &val);

    QString profile() const { return m_profile; }
    void setProfile(const QString &val);

    QString interests() const { return m_interests; }
    void setInterests(const QString &val);

    // Выбранные регионы поступления (пустой список = вся Беларусь)
    QStringList regions() const { return m_regions; }
    void setRegions(const QStringList &val);

    qint32 countTotalScore() const override;
    QJsonObject toJson() const override;

signals:
    void directionChanged();
    void profileChanged();
    void interestsChanged();
    void regionsChanged();

private:
    void syncInterests();

    QString m_direction;
    QString m_profile;
    QString m_interests;
    QStringList m_regions;
};

// Поступающий в ВУЗ (университет)
class UniversityApplicant : public Applicant
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QVariantList exams READ exams NOTIFY examsChanged)
    Q_PROPERTY(QStringList cities READ cities WRITE setCities NOTIFY citiesChanged)

public:
    explicit UniversityApplicant(QObject *parent = nullptr);

    // Выбранные города поступления (пустой список = все города)
    QStringList cities() const { return m_cities; }
    void setCities(const QStringList &val);

    // Ровно 3 предмета: [0] и [1] — ЦЭ (один из них Русский/Белорусский), [2] — ЦТ
    Q_INVOKABLE bool setExams(const QVariantList &examList);
    Q_INVOKABLE void clearExams();
    Q_INVOKABLE QVariantList exams() const;
    Q_INVOKABLE QString validateExams() const;

    qint32 countTotalScore() const override;
    QJsonObject toJson() const override;

signals:
    void examsChanged();
    void citiesChanged();

private:
    static constexpr int SubjectCount = 3;

    struct Subject
    {
        QString m_subject_name;
        int m_subject_score = 0;
    } m_subjects[SubjectCount];

    bool m_examsSet = false;
    QStringList m_cities;

    static QString validate(const Subject *subjects);
};

#endif // APPLICANT_H