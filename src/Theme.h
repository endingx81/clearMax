#pragma once
#include <windows.h>

// tailremote 패널 스타일 공통 테마 (흰 배경, 둥근 카드, 파란 주요 버튼).
// 기능 동작은 바꾸지 않고 그리기만 담당한다.
namespace ClearMaxTheme {

// 다이얼로그 초기화(WM_INITDIALOG) 마지막에 호출. 자식 컨트롤 전체에 테마 적용.
void Apply(HWND hDlg);

// 다이얼로그 프로시저 맨 앞에서 호출. 처리했으면 true와 result 반환.
bool HandleMessage(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam, INT_PTR& result);

} // namespace ClearMaxTheme
