# MJVM — стековая виртуальная машина с управляемой памятью (C++17)

Реализация первого варианта: функции и стек вызовов (15), куча (15), сборщик
мусора (20), ассемблер (6), дизассемблер (2), трассировка (2). Сумма весов — 60.
Это собственный байт-код в стиле JVM, **не** реализация формата Java `.class`.

В исходном проекте уже работали целочисленная ВМ, вызовы, ассемблер и диагностика.
В данной версии они расширены ссылками, объектами, массивами и перемещающим
копирующим GC. Сохранены исходные команды и примеры; загрузчик принимает `.mjb`
версий 1 и 2, новый ассемблер записывает версию 2.

**Документация для команды:** [docs/TEAM_GUIDE.md](docs/TEAM_GUIDE.md) — назначение,
задачи, архитектурные решения и демонстрации по каждому из шести пунктов,
формат байт-кода, контракт новых инструкций и правила изменения кода.
**Перемещение объектов:** [docs/GC_RELOCATION.md](docs/GC_RELOCATION.md) —
двухфазное копирование, физические адреса, демонстрация и тесты.

**Ревизия 2:** [docs/TOOLS_V2.md](docs/TOOLS_V2.md) — верификация до записи, обратимая сборка и улучшенная диагностика.

**Из ревизии 1:** [docs/VERIFIER.md](docs/VERIFIER.md) — CFG, стековые эффекты, вывод типов аргументов, диагностика до исполнения.

## Сборка

Требуются CMake ≥ 3.10, компилятор C++17 (GCC или Clang) и POSIX shell для тестов.
Из корня проекта на Linux / WSL / macOS:

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

При использовании CMake 3.10, где нет `-S/-B` и `--test-dir`:
`mkdir -p build && (cd build && cmake .. && cmake --build . && ctest --output-on-failure)`.

Альтернатива без CMake:

```sh
g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -o mjvm src/main.cpp src/loader.cpp src/verifier.cpp src/vm.cpp src/disasm.cpp src/heap.cpp
g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -Isrc -o mjasm tools/mjasm.cpp src/loader.cpp src/verifier.cpp
ASM_FIXTURE_FLAG=--unchecked sh tests/run_tests.sh ./mjvm ./mjasm
ASM_FIXTURE_FLAG=--unchecked sh tests/run_memory_tests.sh ./mjvm ./mjasm
ASM_FIXTURE_FLAG=--unchecked sh tests/run_verifier_tests.sh ./mjvm ./mjasm
g++ -std=c++17 -O2 -Wall -Wextra -Wpedantic -Isrc -o gc_relocation_tests tests/gc_relocation.cpp src/heap.cpp
./gc_relocation_tests
sh tests/run_tools_tests.sh ./mjvm ./mjasm
```

## Быстрый запуск и демонстрация

```sh
./build/mjasm -o build/factorial.mjb examples/factorial.asm
echo 10 | ./build/mjvm build/factorial.mjb
# n = 3628800

./build/mjasm -o build/heap_gc.mjb examples/heap_gc.asm
./build/mjvm --heap-slots 12 --gc-log build/heap_gc.mjb
# stdout: 42; stderr: три события GC (автоматическое и два явных)

./build/mjasm -o build/gc_relocation.mjb examples/gc_relocation.asm
./build/mjvm --heap-slots 15 --gc-moves build/gc_relocation.mjb
# stdout: 42; stderr: физические адреса до/после и уплотнение кучи

./build/mjasm -o build/arrays.mjb examples/arrays.asm
./build/mjvm --heap-slots 10 build/arrays.mjb
# 3 73

./build/mjasm -o build/ref_calls.mjb examples/ref_calls.asm
./build/mjvm --heap-slots 23 --gc-log build/ref_calls.mjb
# 99 77

./build/mjvm -d build/heap_gc.mjb
./build/mjvm -t --heap-slots 12 --gc-log build/heap_gc.mjb
```

`mjasm [-o output.mjb] input.asm`: без `-o` расширение входного файла заменяется
на `.mjb`. `mjvm -d` только загружает, проверяет и печатает листинг; `-t` и
`--gc-log` и `--gc-moves` пишут диагностику в stderr, не загрязняя stdout программы.

Для повторной сборки листинга: `./build/mjvm --emit-asm build/heap_gc.mjb > build/restored.asm`, затем `./build/mjasm -o build/restored.mjb build/restored.asm`. При обычной сборке ассемблер проверяет итоговую программу до записи.

## Структура

```text
src/
  program.h          формат .mjb, Program, Method, Constant, ReturnKind
  opcodes.h          единая таблица ISA (60 инструкций)
  value.h            тегированные значения int/ref
  heap.h, heap.cpp   полупространства, хэндлы, аллокатор, Cheney GC
  vm.h, vm.cpp       интерпретатор, кадры, корни, трассировка
  loader.cpp         загрузчик и структурная верификация
  verifier.h/.cpp    анализ CFG, стека и типов
  disasm.h/.cpp      дизассемблер
  error.h            категории диагностик
  main.cpp           CLI
 tools/mjasm.cpp     двухпроходный ассемблер
 examples/           исходные и новые демонстрационные программы
 tests/              регрессия и проверки памяти, GC и инструментов
 docs/TEAM_GUIDE.md  руководство команды
 docs/GC_RELOCATION.md  перенос объектов и проверка физического размещения
 CMakeLists.txt      сборка и регистрация тестов
```

## Ограничения

ВМ однопоточная; объекты имеют индексируемые поля без классов, наследования и
метаданных Java. Поля допускают `int` и `ref`, массивы однородны. GC точен по
тегам, но не вычисляет живость локальных переменных (для снятия корня перезапишите
локальную переменную). Загрузчик проверяет структуру, высоту стека и известные типы по CFG;
динамические проверки остаются для неизвестных значений и ошибок исполнения.
Подробности и критерии проверки — в руководстве.
