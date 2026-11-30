# Linux FileGuard

> Linux 기반 실시간 파일 변경 감시 및 파일 무결성 검사 프로그램

Linux FileGuard는 지정된 디렉터리의 파일 생성, 수정, 삭제 및 이름 변경을 실시간으로 감지하는 C 기반 파일 보안 관리 도구입니다. Linux의 `inotify`를 이용하여 파일 변경 이벤트를 수신하고, OpenSSL의 SHA-256 해시 알고리즘으로 파일 내용의 변경 여부를 확인합니다. 현재 파일 정보와 변경 이력은 SQLite 데이터베이스에 저장하며, 명령줄 인터페이스(CLI)를 통해 조회할 수 있습니다.

2026학년도 2학기 오픈소스 프로젝트 교과목의 팀 프로젝트로 개발하였습니다.

## 1. 개발 목적

- 시스템 설정 파일 및 중요 데이터 파일의 변경 사항을 실시간으로 확인
- SHA-256 해시값 비교를 통한 파일 무결성 검사
- 변경 유형에 따른 위험도 분류 및 변경 이력 관리
- Linux 시스템 호출과 오픈소스 라이브러리를 활용한 시스템 프로그래밍 실습

## 2. 주요 기능

| 기능 | 설명 |
| --- | --- |
| 실시간 파일 감시 | `inotify`, `poll()`을 활용한 이벤트 기반 감시 |
| 파일 무결성 검사 | SHA-256 해시값을 계산하고 마지막으로 저장된 값과 비교 |
| 초기 파일 등록 | 감시 시작 시 일반 파일의 해시값을 수집하여 DB에 저장 |
| 파일 변경 감지 | 생성, 수정, 삭제 및 이름 변경 감지 |
| 중복 이벤트 방지 | 내용이 동일하게 재작성되면 새 변경 기록을 생성하지 않음 |
| 위험도 분류 | 변경 유형에 따라 LOW, MEDIUM, HIGH 경고 출력 |
| 변경 이력 관리 | SQLite에 이벤트 발생 시각, 파일명, 변경 전후 해시값 저장 |
| 현재 파일 조회 | `files` 명령으로 마지막으로 수집된 파일 정보 확인 |
| 중복 감시 방지 | `flock()`을 통해 동일 디렉터리의 중복 감시 차단 |
| 정상 종료 | SIGINT, SIGTERM 처리 및 시스템 자원 해제 |
| 자동 시험 | 쉘 스크립트를 이용한 주요 기능 검증 |

## 3. 개발 환경 및 기술 스택

| 구분 | 기술 |
| --- | --- |
| 운영체제 | Linux (Ubuntu) |
| 개발 언어 | C (C11) |
| 컴파일 및 빌드 | GCC, GNU Make |
| 파일 감시 | Linux inotify, poll |
| 무결성 검사 | OpenSSL EVP, SHA-256 |
| 데이터베이스 | SQLite3 |
| 시스템 프로그래밍 | openat, read, fstatat, readdir, flock, sigaction 등 |
| 테스트 | POSIX Shell, grep, awk, sha256sum, cmp |

## 4. 프로젝트 구조

```text
LinuxFileGuard/
├── main.c                 # CLI, 설정 파일 및 경로 처리
├── monitor.c              # 초기 파일 탐색, 실시간 감시, 이벤트 처리
├── monitor.h
├── hash.c                 # SHA-256 해시 연산
├── hash.h
├── database.c             # SQLite 연결, 데이터 저장 및 조회
├── database.h
├── config/
│   └── settings.conf      # 기본 감시 경로와 DB 경로
├── data/
│   └── .gitkeep          # DB 저장 디렉터리 유지
├── test_files/
│   └── test.txt           # 감시 시험용 파일
├── tests/
│   └── scenario.sh       # 자동 기능 시험 스크립트
├── Makefile               # 빌드 및 테스트 관리
├── .gitignore
└── README.md
```

## 5. 시스템 동작 방식

```mermaid
flowchart TD
    A[CLI 및 설정 처리] --> B[DB 연결 및 감시 경로 확인]
    B --> C[inotify 감시 등록 및 초기 파일 탐색]
    C --> D[SHA-256 계산 및 기준 정보 저장]
    D --> E[파일 변경 이벤트 대기]
    E --> F[파일 상태 확인 및 해시 비교]
    F --> G{기록할 변경 발생?}
    G -->|아니오| E
    G -->|예| H[이벤트 및 위험도 분류]
    H --> I[파일 정보 갱신 및 변경 이력 저장]
    I --> J[경고 메시지 출력]
    J --> E
```

감시 시작 시 지정된 디렉터리의 일반 파일을 탐색하여 기준 해시를 등록합니다. 이후 이벤트가 발생하면 파일의 상태와 이전 해시를 확인합니다. 변경이 있는 경우 SQLite 트랜잭션으로 파일 정보와 이벤트를 함께 갱신하고, 경고 메시지를 출력합니다. SIGINT 또는 SIGTERM을 수신하면 감시를 종료합니다.

### 이벤트 및 위험도

| 이벤트 | 위험도 | 발생 조건 |
| --- | --- | --- |
| `CREATED` | LOW | 등록되지 않은 일반 파일이 확인됨 |
| `MODIFIED` | MEDIUM | 추적 중인 파일의 내용이 변경됨 |
| `DELETED` | HIGH | 추적 중인 일반 파일이 사라지거나 감시 대상에서 제외됨 |

파일 이름 변경은 경로를 기준으로 처리합니다. 새로운 이름으로 변경한 경우 기존 이름에 대한 삭제 이벤트와 새 이름에 대한 생성 이벤트가 기록됩니다. 위험도는 변경 유형에 따른 우선순위이며, 악성 행위 여부를 판정하는 것은 아닙니다.

## 6. 설치 및 빌드

Ubuntu 터미널에서 프로젝트 디렉터리로 이동한 후 다음 명령을 실행합니다.

```bash
sudo apt update
sudo apt install build-essential libssl-dev libsqlite3-dev
make
```

SQLite DB를 직접 조회하려면 명령줄 도구도 설치합니다.

```bash
sudo apt install sqlite3
```

빌드 결과물은 `fileguard` 실행 파일입니다.

```bash
./fileguard -h
```

빌드 결과물을 정리하려면 다음 명령을 사용합니다. 소스코드와 DB는 삭제하지 않습니다.

```bash
make clean
```

## 7. 사용 방법

```text
Usage: fileguard [-c CONFIG] [-d DATABASE] watch [DIRECTORY]
       fileguard [-c CONFIG] [-d DATABASE] logs|files
```

| 명령어 및 옵션 | 설명 |
| --- | --- |
| `watch [DIRECTORY]` | 지정 디렉터리 감시 시작 (생략 시 설정값 사용) |
| `files` | DB에 저장된 현재 파일 정보 및 SHA-256 조회 |
| `logs` | DB에 저장된 변경 이력 조회 |
| `-c CONFIG` | 설정 파일 경로 지정 |
| `-d DATABASE` | 데이터베이스 경로 지정 |
| `-h` | 사용법 출력 |

### 기본 설정

`config/settings.conf` 파일에서 감시 경로 및 데이터베이스 경로를 지정할 수 있습니다.

```ini
watch_path = test_files
db_path = data/security.db
```

상대 경로는 프로그램을 실행하는 디렉터리를 기준으로 해석됩니다. 명령줄에서 지정한 경로가 설정 파일의 값보다 우선합니다. DB의 상위 디렉터리는 미리 생성하고 DB 파일은 감시 디렉터리 외부에 배치해야 합니다.

```bash
./fileguard watch
./fileguard watch /home/user/documents
./fileguard -c config/settings.conf -d data/custom.db watch test_files
```

위 명령은 각각 독립적인 감시 실행 예시입니다. 동일한 감시 디렉터리에 여러 프로세스를 실행하지 마세요.

## 8. 실행 예제

두 터미널 모두 프로젝트의 최상위 디렉터리에서 실행합니다. 예제는 실제 파일과 기존 DB에 영향을 주지 않도록 별도의 임시 작업 공간을 사용합니다.

### 터미널 1: 파일 감시 시작

```bash
demo=$(mktemp -d /tmp/fileguard-demo.XXXXXX)
mkdir "$demo/watch"
printf 'Original Data\n' > "$demo/watch/important.txt"
printf 'Demo directory: %s\n' "$demo"
./fileguard -d "$demo/fileguard.db" watch "$demo/watch"
```

`Watching ... (Ctrl+C to stop)` 메시지가 출력되면 터미널 2에서 파일 변경 시험을 진행합니다.

### 터미널 2: 파일 변경 시험

첫 번째 터미널에서 출력된 임시 디렉터리 경로를 입력합니다.

```bash
read -r -p 'Demo directory: ' demo
```

다음 명령은 한 줄씩 실행하고 감시 터미널의 출력을 확인합니다.

```bash
touch "$demo/watch/sample.txt"
printf 'Modified Data\n' >> "$demo/watch/important.txt"
# 동일한 내용으로 다시 작성 (새 수정 이벤트가 없어야 함)
printf 'Original Data\nModified Data\n' > "$demo/watch/important.txt"
mv "$demo/watch/sample.txt" "$demo/watch/renamed.txt"
rm "$demo/watch/renamed.txt"
```

예상 출력 예시:

```text
[LOW] CREATED sample.txt
[MEDIUM] MODIFIED important.txt
[HIGH] DELETED sample.txt
[LOW] CREATED renamed.txt
[HIGH] DELETED renamed.txt
```

현재 파일 정보 및 변경 이력 조회:

```bash
./fileguard -d "$demo/fileguard.db" files
./fileguard -d "$demo/fileguard.db" logs
```

감시를 종료하려면 터미널 1에서 `Ctrl+C`를 입력합니다. 정상 종료 시 `Monitoring stopped` 메시지가 출력됩니다.

## 9. 데이터베이스 구조

SQLite 데이터베이스는 처음 실행할 때 자동으로 생성됩니다.

### files — 마지막으로 확인한 파일 정보

| 필드 | 자료형 | 설명 |
| --- | --- | --- |
| root | TEXT | 감시 디렉터리 경로 (복합 PK) |
| name | TEXT | 파일 이름 (복합 PK) |
| sha256 | TEXT | 마지막으로 저장된 SHA-256 해시값 |

### events — 파일 변경 이력

| 필드 | 자료형 | 설명 |
| --- | --- | --- |
| id | INTEGER | 이벤트 번호 (PK) |
| time | TEXT | 이벤트 기록 시각 (UTC) |
| root | TEXT | 감시 디렉터리 경로 |
| name | TEXT | 변경 대상 파일 이름 |
| type | TEXT | 변경 유형 |
| risk | TEXT | 위험도 |
| old_hash | TEXT | 변경 이전 해시값 (NULL 가능) |
| new_hash | TEXT | 변경 이후 해시값 (NULL 가능) |

두 테이블은 `root`, `name`을 통해 논리적으로 연관되며, 별도의 외래키 제약조건은 사용하지 않습니다. 파일이 삭제된 이후에도 변경 이력은 보존됩니다.

SQLite CLI를 통한 추가 조회 예시 (위 실행 예제의 DB 사용):

```bash
sqlite3 "$demo/fileguard.db" '.schema'
sqlite3 -header -column "$demo/fileguard.db" \
  'SELECT id, time, name, type, risk FROM events ORDER BY id;'
sqlite3 -header -column "$demo/fileguard.db" \
  'SELECT risk, COUNT(*) AS count FROM events GROUP BY risk;'
```

위험도별 집계는 SQLite 질의문을 활용한 추가 분석이며 FileGuard 자체의 별도 명령은 아닙니다.

## 10. 자동 기능 시험

```bash
make test
```

`tests/scenario.sh`는 임시 디렉터리와 DB를 생성하여 초기 해시 등록, 일반 파일 이외의 파일 제외, 파일 생성·수정·삭제·이름 변경, 동일 내용 재작성, 해시 및 이벤트 이력 조회, 중복 감시 차단, 감시 디렉터리 내부 DB 배치 거부, SIGINT·SIGTERM 종료, 재시작 후 이력 보존, 감시 디렉터리 삭제 등을 검증합니다.

프로젝트 결과보고서에 기록된 시험 결과:

```text
sh tests/scenario.sh
FileGuard scenario passed.
```

종료 코드 `0`을 반환하여 자동 시험 시나리오를 통과했습니다.

## 11. 팀 구성 및 역할

| 팀원 | 담당 역할 |
| --- | --- |
| 송선호 | 전체 시스템 설계, 메인 프로그램, 파일 무결성 검사, 프로그램 통합 |
| 우예찬 | inotify 실시간 파일 감시, 변경 이벤트 처리, 위험도 분류, 중복 감시 및 시그널 처리 |
| 한유지 | SQLite 데이터베이스 설계 및 구현, 파일 정보와 변경 이력 조회, 자동 시험 |

## 12. 구현 범위 및 향후 개선 방향

- 현재 버전은 지정한 디렉터리 바로 아래의 일반 파일만 감시합니다. 하위 디렉터리, 심볼릭 링크 및 FIFO 등은 감시 대상에서 제외합니다.
- 생성 직후 내용이 쓰인 파일은 이벤트 처리 시점에 따라 생성 및 수정 기록이 모두 남을 수 있습니다. 짧게 생성됐다가 사라진 파일이나 연속 쓰기의 중간 상태는 놓칠 수 있습니다.
- 프로그램을 재시작하면 기준 해시값을 새로 수집하고 기존 변경 이력을 보존합니다. 감시가 중단된 동안의 변경 이력은 소급하여 기록하지 않습니다.
- 감시 디렉터리가 사라지거나 inotify 이벤트 큐가 넘치면 오류를 출력하고 종료합니다. DB 및 감시 경로에 대한 적절한 접근 권한 관리가 필요합니다.
- 향후 재귀적 디렉터리 감시, 오프라인 변경 검사, 원격 보안 알림, GUI 등을 추가할 수 있습니다.

## 13. 라이선스

현재 제공된 소스 배포본에는 별도의 `LICENSE` 파일이 포함되어 있지 않습니다. 공개 배포 전 팀에서 라이선스를 확정하고 해당 라이선스 전문을 저장소에 추가할 예정입니다.
