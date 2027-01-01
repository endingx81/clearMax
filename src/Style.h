#pragma once
#include <windows.h>

// clearMax 최소 스타일: 흰 배경 + 버튼 모양만 바꾼다.
// 리스트/탭/입력칸/레이아웃/스크롤 코드는 건드리지 않는다 (2027-01-01 사용자 지시).
namespace ClearMaxStyle {
// 다이얼로그 초기화 시 한 번 호출: 푸시버튼만 오너드로우로 전환한다.
void Apply(HWND hDlg);
// 각 다이얼로그 프로시저 맨 앞에서 호출. 처리했으면 true와 result를 반환한다.
bool HandleMessage(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam, INT_PTR& result);
}
