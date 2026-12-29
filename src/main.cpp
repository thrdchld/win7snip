#define UNICODE
#define _UNICODE
#define WINVER 0x0601
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <string>
#include <vector>
#include <fstream>
#include <sstream>

static HINSTANCE g_inst;
static HWND g_main, g_output, g_status;
static HBITMAP g_capture;
static int g_w=0,g_h=0;
static const wchar_t* APP_TITLE=L"Win7Snip";

static void status(const std::wstring& s){ SetWindowTextW(g_status,s.c_str()); }
static HBITMAP screen_bitmap(int& w,int& h){
  HDC src=GetDC(nullptr); w=GetSystemMetrics(SM_CXVIRTUALSCREEN); h=GetSystemMetrics(SM_CYVIRTUALSCREEN);
  int x=GetSystemMetrics(SM_XVIRTUALSCREEN), y=GetSystemMetrics(SM_YVIRTUALSCREEN);
  HDC mem=CreateCompatibleDC(src); HBITMAP bm=CreateCompatibleBitmap(src,w,h); HGDIOBJ old=SelectObject(mem,bm);
  BitBlt(mem,0,0,w,h,src,x,y,SRCCOPY|CAPTUREBLT); SelectObject(mem,old); DeleteDC(mem); ReleaseDC(nullptr,src); return bm;
}
static bool save_bmp(HBITMAP bm,int w,int h,const wchar_t* path){
  BITMAPINFO bi{}; bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER); bi.bmiHeader.biWidth=w; bi.bmiHeader.biHeight=h;
  bi.bmiHeader.biPlanes=1; bi.bmiHeader.biBitCount=24; bi.bmiHeader.biCompression=BI_RGB;
  DWORD stride=((w*3+3)&~3), bytes=stride*h; std::vector<BYTE> pixels(bytes);
  HDC dc=GetDC(nullptr); int got=GetDIBits(dc,bm,0,h,pixels.data(),&bi,DIB_RGB_COLORS); ReleaseDC(nullptr,dc); if(!got)return false;
  BITMAPFILEHEADER fh{}; fh.bfType=0x4D42; fh.bfOffBits=sizeof(fh)+sizeof(BITMAPINFOHEADER); fh.bfSize=fh.bfOffBits+bytes;
  std::ofstream f(path,std::ios::binary); if(!f)return false; f.write((char*)&fh,sizeof(fh)); f.write((char*)&bi.bmiHeader,sizeof(bi.bmiHeader)); f.write((char*)pixels.data(),bytes); return !!f;
}
static void copy_bitmap(){
  if(!g_capture)return; OpenClipboard(g_main); EmptyClipboard(); SetClipboardData(CF_BITMAP,CopyImage(g_capture,IMAGE_BITMAP,0,0,LR_CREATEDIBSECTION)); CloseClipboard(); status(L"Image copied to clipboard.");
}
static void save_capture(){
  if(!g_capture){status(L"Capture a region first.");return;}
  wchar_t path[MAX_PATH]=L"Screenshot.bmp"; OPENFILENAMEW ofn{}; ofn.lStructSize=sizeof(ofn);ofn.hwndOwner=g_main;ofn.lpstrFilter=L"Bitmap image (*.bmp)\0*.bmp\0All files\0*.*\0";ofn.lpstrFile=path;ofn.nMaxFile=MAX_PATH;ofn.Flags=OFN_OVERWRITEPROMPT|OFN_PATHMUSTEXIST;ofn.lpstrDefExt=L"bmp";
  if(GetSaveFileNameW(&ofn)){ if(save_bmp(g_capture,g_w,g_h,path))status(L"Saved screenshot.");else status(L"Could not save image.");}
}
static void run_ocr(){
  if(!g_capture){status(L"Capture a region before OCR.");return;}
  wchar_t exe[MAX_PATH]=L"tesseract.exe"; wchar_t path[MAX_PATH]=L"winsnip-ocr.bmp"; wchar_t out[MAX_PATH]=L"winsnip-ocr";
  if(!save_bmp(g_capture,g_w,g_h,path)){status(L"Could not prepare image for OCR.");return;}
  // Tesseract 4.x/5.x CLI may be placed beside Win7Snip.exe with its tessdata folder.
  std::wstring cmd=L"\""+std::wstring(exe)+L"\" \""+path+L"\" \""+out+L"\" -l ind+eng";
  STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};
  if(!CreateProcessW(nullptr,&cmd[0],nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&si,&pi)){
    status(L"OCR engine not found. Put a Win7-compatible tesseract.exe beside Win7Snip.exe.");return;
  }
  WaitForSingleObject(pi.hProcess,30000); DWORD code=1;GetExitCodeProcess(pi.hProcess,&code);CloseHandle(pi.hThread);CloseHandle(pi.hProcess);
  std::wifstream f(L"winsnip-ocr.txt"); std::wstringstream ss;ss<<f.rdbuf();std::wstring result=ss.str();
  if(code==0 && !result.empty()){SetWindowTextW(g_output,result.c_str());status(L"OCR complete (Indonesian + English).");}
  else status(L"OCR failed. Check Tesseract and ind/eng language data.");
  DeleteFileW(path);DeleteFileW(L"winsnip-ocr.txt");
}
struct SelectState{HBITMAP bg;int sw,sh;POINT start;bool dragging;};
static SelectState sel{};
static LRESULT CALLBACK select_proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp){
  switch(msg){
  case WM_PAINT:{PAINTSTRUCT ps;HDC dc=BeginPaint(hwnd,&ps);HDC m=CreateCompatibleDC(dc);HGDIOBJ old=SelectObject(m,sel.bg);BitBlt(dc,0,0,sel.sw,sel.sh,m,0,0,SRCCOPY);SelectObject(m,old);DeleteDC(m);
    RECT r{};GetClientRect(hwnd,&r);HBRUSH shade=CreateSolidBrush(RGB(0,0,0));SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(255,255,255));TextOutW(dc,20,20,L"Drag to select a region. Press Esc to cancel.",42);
    if(sel.dragging){RECT q{sel.start.x,sel.start.y,GET_X_LPARAM(lp),GET_Y_LPARAM(lp)}; (void)q;} DeleteObject(shade);EndPaint(hwnd,&ps);return 0;}
  case WM_LBUTTONDOWN:sel.start={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};sel.dragging=true;SetCapture(hwnd);return 0;
  case WM_LBUTTONUP:if(sel.dragging){POINT end{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};sel.dragging=false;ReleaseCapture();int x=min(sel.start.x,end.x),y=min(sel.start.y,end.y),w=abs(end.x-sel.start.x),h=abs(end.y-sel.start.y);
    if(w>3&&h>3){HDC s=CreateCompatibleDC(nullptr);HBITMAP bm=CreateCompatibleBitmap(GetDC(hwnd),w,h);HGDIOBJ old=SelectObject(s,bm);HDC src=CreateCompatibleDC(nullptr);HGDIOBJ ob=SelectObject(src,sel.bg);BitBlt(s,0,0,w,h,src,x,y,SRCCOPY);SelectObject(src,ob);DeleteDC(src);SelectObject(s,old);DeleteDC(s);if(g_capture)DeleteObject(g_capture);g_capture=bm;g_w=w;g_h=h;status(L"Region captured.");}
    DestroyWindow(hwnd);}return 0;
  case WM_KEYDOWN:if(wp==VK_ESCAPE)DestroyWindow(hwnd);return 0;
  case WM_DESTROY:if(sel.bg){DeleteObject(sel.bg);sel.bg=nullptr;}return 0;
  }return DefWindowProcW(hwnd,msg,wp,lp);
}
static void capture_region(){
  sel.bg=screen_bitmap(sel.sw,sel.sh);sel.dragging=false;
  static bool registered=false;if(!registered){WNDCLASSW wc{};wc.lpfnWndProc=select_proc;wc.hInstance=g_inst;wc.lpszClassName=L"Win7SnipSelect";wc.hCursor=LoadCursor(nullptr,IDC_CROSS);RegisterClassW(&wc);registered=true;}
  HWND overlay=CreateWindowExW(WS_EX_TOPMOST|WS_EX_TOOLWINDOW,L"Win7SnipSelect",L"Select region",WS_POPUP,GetSystemMetrics(SM_XVIRTUALSCREEN),GetSystemMetrics(SM_YVIRTUALSCREEN),sel.sw,sel.sh,nullptr,nullptr,g_inst,nullptr);
  ShowWindow(overlay,SW_SHOW);SetForegroundWindow(overlay);
}
static LRESULT CALLBACK main_proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp){
  switch(msg){
  case WM_CREATE:
    CreateWindowW(L"BUTTON",L"Capture region",WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON,16,16,130,32,hwnd,(HMENU)1,g_inst,nullptr);
    CreateWindowW(L"BUTTON",L"Save image",WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON,154,16,100,32,hwnd,(HMENU)2,g_inst,nullptr);
    CreateWindowW(L"BUTTON",L"Copy image",WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON,262,16,100,32,hwnd,(HMENU)3,g_inst,nullptr);
    CreateWindowW(L"BUTTON",L"Run OCR",WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON,370,16,90,32,hwnd,(HMENU)4,g_inst,nullptr);
    g_output=CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",L"OCR text will appear here.",WS_CHILD|WS_VISIBLE|WS_VSCROLL|ES_MULTILINE|ES_AUTOVSCROLL|ES_WANTRETURN,16,62,560,280,hwnd,(HMENU)5,g_inst,nullptr);
    g_status=CreateWindowW(L"STATIC",L"Ready. Select a screen region to begin.",WS_CHILD|WS_VISIBLE,16,352,560,24,hwnd,nullptr,g_inst,nullptr);return 0;
  case WM_COMMAND:switch(LOWORD(wp)){case 1:capture_region();break;case 2:save_capture();break;case 3:copy_bitmap();break;case 4:run_ocr();break;}return 0;
  case WM_SIZE:if(g_output)MoveWindow(g_output,16,62,LOWORD(lp)-32,HIWORD(lp)-100,TRUE);if(g_status)MoveWindow(g_status,16,HIWORD(lp)-30,LOWORD(lp)-32,22,TRUE);return 0;
  case WM_DESTROY:if(g_capture)DeleteObject(g_capture);PostQuitMessage(0);return 0;
  }return DefWindowProcW(hwnd,msg,wp,lp);
}
int WINAPI wWinMain(HINSTANCE h,HINSTANCE,LPWSTR,int show){
  g_inst=h;INITCOMMONCONTROLSEX ic{sizeof(ic),ICC_STANDARD_CLASSES};InitCommonControlsEx(&ic);
  WNDCLASSW wc{};wc.lpfnWndProc=main_proc;wc.hInstance=h;wc.hCursor=LoadCursor(nullptr,IDC_ARROW);wc.hbrBackground=(HBRUSH)(COLOR_WINDOW+1);wc.lpszClassName=L"Win7SnipMain";RegisterClassW(&wc);
  g_main=CreateWindowW(wc.lpszClassName,APP_TITLE,WS_OVERLAPPEDWINDOW|WS_VISIBLE,CW_USEDEFAULT,CW_USEDEFAULT,610,440,nullptr,nullptr,h,nullptr);
  if(!g_main)return 1;ShowWindow(g_main,show);UpdateWindow(g_main);MSG m;while(GetMessageW(&m,nullptr,0,0)>0){TranslateMessage(&m);DispatchMessageW(&m);}return (int)m.wParam;
}
