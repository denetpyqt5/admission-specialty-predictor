#ifndef EDUCATION_H
#define EDUCATION_H

#include <QString>
#include <QStringList>

#include <memory>
#include <utility>
#include <vector>

// ==========================================
// Специальности
// ==========================================
class Speciality
{
public:
    virtual ~Speciality() = default;

    QString name() const { return m_speciality_name; }
    void setName(const QString &val) { m_speciality_name = val; }

    float contest() const { return m_contest; }
    void setContest(float val) { m_contest = val; }

private:
    QString m_speciality_name;
    float m_contest = 0.0f;
};

class CollegeSpeciality : public Speciality
{
public:
    QString domain() const { return m_domain; }
    void setDomain(const QString &val) { m_domain = val; }

private:
    QString m_domain;
};

class UniversitySpeciality : public Speciality
{
public:
    QStringList universitySubjects() const { return m_university_subjects; }
    void setUniversitySubjects(const QStringList &val) { m_university_subjects = val; }

    int admissionScore() const { return m_admission_score; }
    void setAdmissionScore(int val) { m_admission_score = val; }

private:
    QStringList m_university_subjects;
    int m_admission_score = 0;
};

// ==========================================
// Факультет
// ==========================================
class Faculty
{
public:
    QString name() const { return m_faculty_name; }
    void setName(const QString &val) { m_faculty_name = val; }

    // Хранение по указателю: vector<Speciality> по значению обрезал бы
    // CollegeSpeciality / UniversitySpeciality до базового класса (slicing).
    void addSpeciality(std::unique_ptr<Speciality> speciality)
    {
        m_specialities.push_back(std::move(speciality));
    }

    const std::vector<std::unique_ptr<Speciality>> &specialities() const { return m_specialities; }

private:
    QString m_faculty_name;
    std::vector<std::unique_ptr<Speciality>> m_specialities;
};

// ==========================================
// Учреждения образования
// ==========================================
class EducationDepartment
{
public:
    EducationDepartment() = default;
    EducationDepartment(EducationDepartment &&) = default;
    EducationDepartment &operator=(EducationDepartment &&) = default;
    virtual ~EducationDepartment() = default;

    QString name() const { return m_department_name; }
    void setName(const QString &val) { m_department_name = val; }

    QString city() const { return m_city; }
    void setCity(const QString &val) { m_city = val; }

    QString region() const { return m_region; }
    void setRegion(const QString &val) { m_region = val; }

    void addFaculty(Faculty faculty) { m_faculties.push_back(std::move(faculty)); }
    const std::vector<Faculty> &faculties() const { return m_faculties; }

private:
    QString m_department_name;
    std::vector<Faculty> m_faculties;
    QString m_city, m_region;
};

class College : public EducationDepartment
{
};

class University : public EducationDepartment
{
};

#endif // EDUCATION_H
