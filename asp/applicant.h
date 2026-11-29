#ifndef APPLICANT_H
#define APPLICANT_H

#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

// Абстрактный класс
class Applicant : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Applicant is an abstract base class")

    Q_PROPERTY(QString fullName READ getFullName WRITE setFullName NOTIFY fullNameChanged)
    Q_PROPERTY(qreal gpa READ getGPA WRITE setGPA NOTIFY gpaChanged)
    Q_PROPERTY(QString preferredRegion READ preferredRegion WRITE setPreferredRegion NOTIFY preferredRegionChanged)
    Q_PROPERTY(QString preferredCity READ preferredCity WRITE setPreferredCity NOTIFY preferredCityChanged)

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

    // Предпочтительное место учёбы (пустая строка = «любое»)
    QString preferredRegion() const { return m_region; }
    void setPreferredRegion(const QString &val);

    QString preferredCity() const { return m_city; }
    void setPreferredCity(const QString &val);

    Q_INVOKABLE virtual qint32 countTotalScore() const = 0;
    Q_INVOKABLE virtual QJsonObject toJson() const;

signals:
    void fullNameChanged();
    void gpaChanged();
    void preferredRegionChanged();
    void preferredCityChanged();
    void errorOccurred(const QString &errorMessage);

protected:
    QString m_name;
    float m_gpa = 0.0f;
    QString m_region;
    QString m_city;
};

class CollegeApplicant : public Applicant
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QString interests READ interests WRITE setInterests NOTIFY interestsChanged)

public:
    explicit CollegeApplicant(QObject *parent = nullptr);

    QString interests() const { return m_interests; }
    void setInterests(const QString &val);

    qint32 countTotalScore() const override;
    QJsonObject toJson() const override;

signals:
    void interestsChanged();

private:
    QString m_interests;
};

class UniversityApplicant : public Applicant
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(QVariantList exams READ exams NOTIFY examsChanged)
    Q_PROPERTY(bool budget READ budget WRITE setBudget NOTIFY budgetChanged)

public:
    explicit UniversityApplicant(QObject *parent = nullptr);

    // Желаемая форма обучения: true — бюджет, false — платно
    bool budget() const { return m_budget; }
    void setBudget(bool val);

    // Ровно 3 предмета: [0] и [1] — ЦЭ (один из них Русский/Белорусский), [2] — ЦТ
    Q_INVOKABLE bool setExams(const QVariantList &examList);
    Q_INVOKABLE void clearExams();
    Q_INVOKABLE QVariantList exams() const;
    Q_INVOKABLE QString validateExams() const;

    qint32 countTotalScore() const override;
    QJsonObject toJson() const override;

signals:
    void examsChanged();
    void budgetChanged();

private:
    static constexpr int SubjectCount = 3;

    struct Subject
    {
        QString m_subject_name;
        int m_subject_score = 0;
    } m_subjects[SubjectCount];

    bool m_examsSet = false;
    bool m_budget = true;

    static QString validate(const Subject *subjects);
};

#endif // APPLICANT_H
