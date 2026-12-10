# Admission Speciality Predictor (ASP)

Десктопное приложение на Qt 6.12 / Qt Quick (C++ + QML + SQLite) для подбора специальностей в колледжи (ССУЗ) и университеты (ВУЗ) Беларуси.

## Структура проекта

```text
asp/
├── .gitignore
├── CMakeLists.txt
├── README.md
├── main.cpp
├── Main.qml
├── applicant.h / applicant.cpp
├── constants.h
├── education.h
├── admissionmatcher.h / admissionmatcher.cpp
├── irecommendationservice.h
├── mockrecommendationservice.h / mockrecommendationservice.cpp
├── sqliterecommendationservice.h / sqliterecommendationservice.cpp
└── parser.cpp
```

## Сборка проекта (Windows, Qt 6.12, MinGW)

```bash
cmake -S . -B build -G "MinGW Makefiles" ^
  -DCMAKE_PREFIX_PATH="D:/QtCreator/6.12.1/mingw_64" ^
  -DCMAKE_BUILD_TYPE=Release

cmake --build build --parallel
```

Соберутся два исполняемых файла:
* **`parser.exe`** — консольный парсер сайта `kudapostupat.by`, создающий SQLite-базу `kudapostupat.db`.
* **`appasp.exe`** — основное GUI-приложение.

## Первый запуск

1. Запустите парсер, чтобы заполнить локальную базу данных `kudapostupat.db`:
   ```bash
   # Быстрый тест на первых 15 заведениях:
   parser.exe 15

   # Полная загрузка всех ВУЗов и колледжей:
   parser.exe
   ```
2. Убедитесь, что `kudapostupat.db` находится рядом с `appasp.exe` (либо в корне проекта, либо укажите путь в переменной окружения `ASP_API_ENDPOINT`).
3. Запустите `appasp.exe`.

## Архитектура цепочки данных

1. **UI (`Main.qml` + `Applicant`)** — валидирует ввод, собирает унифицированный JSON-запрос и отправляет его в `IRecommendationService::submitRequest()`.
2. **БД-сервис (`SqliteRecommendationService`)** — асинхронно (в отдельном `QThread`) ищет подходящие программы в `kudapostupat.db`, отфильтровывает по типу, форме финансирования, городам/регионам и предметам/направлению, после чего отдаёт `QJsonArray` через `resultsReady`.
3. **Модуль ранжирования (`AdmissionMatcher`)** — вычисляет оценку соответствия (`0..1`), отбирает варианты `> 75%`, сортирует по убыванию и выделяет `> 90%` плашкой «★ Рекомендуем».
