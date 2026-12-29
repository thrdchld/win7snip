#define UNICODE
#define _UNICODE
#define WINVER 0x0601
#define _WIN32_WINNT 0x0601
#define NOMINMAX
#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <string>
#include <vector>
#include <fstream>
#include <algorithm>
#include <cstdlib>

static HINSTANCE g_inst;
static HWND g_main, g_output, g_status;
static HBITMAP g_capture;
static int g_w=0,g_h=0;
static const wchar_t* APP_TITLE=L"Win7Snip";
static void status(const std::wstring& s){SetWindowTextW(g_status,s.c_str());}
static HBITMAP screen_bitmap(int& w,int& h){
 HDC src=GetDC(nullptr);w=GetSystemMetrics(SM_CXVIRTUALSCREEN);h=GetSystemMetrics(SM_CYVIRTUALSCREEN);
 int x=GetSystemMetrics(SM_XVIRTUALSCREEN),y=GetSystemMetrics(SM_YVIRTUALSCREEN);
 HDC mem=CreateCompatibleDC(src);HBITMAP bm=CreateCompatibleBitmap(src,w,h);HGDIOBJ old=SelectObject(mem,bm);
 BitBlt(mem,0,0,w,h,src,x,y,SRCCOPY|CAPTUREBLT);SelectObject(mem,old);DeleteDC(mem);ReleaseDC(nullptr,src);return bm;
}
static bool save_bmp(HBITMAP bm,int w,int h,const wchar_t* path){
 BITMAPINFO bi{};bi.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);bi.bmiHeader.biWidth=w;bi.bmiHeader.biHeight=h;bi.bmiHeader.biPlanes=1;bi.bmiHeader.biBitCount=24;bi.bmiHeader.biCompression=BI_RGB;
 DWORD stride=((w*3+3)&~3),bytes=stride*h;std::vector<BYTE> pixels(bytes);HDC dc=GetDC(nullptr);
 int got=GetDIBits(dc,bm,0,h,pixels.data(),&bi,DIB_RGB_COLORS);ReleaseDC(nullptr,dc);if(!got)return false;
 BITMAPFILEHEADER fh{};fh.bfType=0x4D42;fh.bfOffBits=sizeof(fh)+sizeof(BITMAPINFOHEADER);fh.bfSize=fh.bfOffBits+bytes;
 std::ofstream f(path,std::ios::binary);if(!f)return false;f.write((char*)&fh,sizeof(fh));f.write((char*)&bi.bmiHeader,sizeof(bi.bmiHeader));f.write((char*)pixels.data(),bytes);return !!f;
}
static void copy_bitmap(){if(!g_capture)return;if(OpenClipboard(g_main)){EmptyClipboard();SetClipboardData(CF_BITMAP,CopyImage(g_capture,IMAGE_BITMAP,0,0,LR_CREATEDIBSECTION));CloseClipboard();status(L"Image copied to clipboard.");}}
static void save_capture(){
 if(!g_capture){status(L"Capture a region first.");return;}wchar_t path[MAX_PATH]=L"Screenshot.bmp";OPENFILENAMEW ofn{};ofn.lStructSize=sizeof(ofn);ofn.hwndOwner=g_main;ofn.lpstrFilter=L"Bitmap image (*.bmp)\0*.bmp\0All files\0*.*\0";ofn.lpstrFile=path;ofn.nMaxFile=MAX_PATH;ofn.Flags=OFN_OVERWRITEPROMPT|OFN_PATHMUSTEXIST;ofn.lpstrDefExt=L"bmp";
 if(GetSaveFileNameW(&ofn)){if(save_bmp(g_capture,g_w,g_h,path))status(L"Saved screenshot.");else status(L"Could not save image.");}
}
static std::wstring utf8_to_wide(const std::string& s){if(s.empty())return L"";int n=MultiByteToWideChar(CP_UTF8,0,s.c_str(),(int)s.size(),nullptr,0);if(n<=0)return L"OCR output encoding error.";std::wstring w(n,L'\0');MultiByteToWideChar(CP_UTF8,0,s.c_str(),(int)s.size(),&w[0],n);return w;}
static std::wstring app_dir(){
 wchar_t p[MAX_PATH]={0};GetModuleFileNameW(nullptr,p,MAX_PATH);std::wstring s=p;size_t n=s.find_last_of(L"\\/");
 if(n!=std::wstring::npos)s.resize(n);return s;
}
static void run_ocr(){
 if(!g_capture){status(L"Capture a region before OCR.");return;}
 std::wstring root=app_dir(),ocr=root+L"\\ocr",engine=ocr+L"\\tesseract.exe",data=ocr+L"\\tessdata";
 if(GetFileAttributesW(engine.c_str())==INVALID_FILE_ATTRIBUTES){status(L"Bundled OCR engine is missing.");return;}
 wchar_t tempDir[MAX_PATH]={0},tempFile[MAX_PATH]={0};if(!GetTempPathW(MAX_PATH,tempDir)||!GetTempFileNameW(tempDir,L"w7s",0,tempFile)){status(L"Cannot create temporary OCR file.");return;}
 std::wstring input=tempFile;DeleteFileW(input.c_str());input+=L".bmp";
 std::wstring output=tempFile;DeleteFileW(output.c_str());
 if(!save_bmp(g_capture,g_w,g_h,input.c_str())){status(L"Could not prepare image for OCR.");return;}
 std::wstring txt=output+L".txt";
 std::wstring cmd=L"\""+engine+L"\" \""+input+L"\" \""+output+L"\" -l ind+eng --tessdata-dir \""+data+L"\"";
 STARTUPINFOW si{};si.cb=sizeof(si);PROCESS_INFORMATION pi{};
 BOOL started=CreateProcessW(engine.c_str(),&cmd[0],nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,ocr.c_str(),&si,&pi);
 if(!started){status(L"Could not start bundled OCR engine.");DeleteFileW(input.c_str());return;}
 DWORD wait=WaitForSingleObject(pi.hProcess,60000),code=1;
 if(wait==WAIT_TIMEOUT){TerminateProcess(pi.hProcess,1);status(L"OCR timed out after 60 seconds.");}else GetExitCodeProcess(pi.hProcess,&code);
 CloseHandle(pi.hThread);CloseHandle(pi.hProcess);
 std::ifstream f(txt.c_str(),std::ios::binary);std::string raw((std::istreambuf_iterator<char>(f)),std::istreambuf_iterator<char>());std::wstring result=utf8_to_wide(raw);
 if(wait!=WAIT_TIMEOUT&&code==0){SetWindowTextW(g_output,result.c_str());status(L"OCR complete (Indonesian + English).");}
 else if(wait!=WAIT_TIMEOUT)status(L"OCR failed. Check bundled language data.");
 DeleteFileW(input.c_str());DeleteFileW(txt.c_str());
}
struct SelectState{HBITMAP bg=nullptr;int sw=0,sh=0;POINT start{},current{};bool dragging=false;}sel;
static LRESULT CALLBACK select_proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp){
 switch(msg){
 case WM_PAINT:{PAINTSTRUCT ps;HDC dc=BeginPaint(hwnd,&ps);HDC m=CreateCompatibleDC(dc);HGDIOBJ old=SelectObject(m,sel.bg);BitBlt(dc,0,0,sel.sw,sel.sh,m,0,0,SRCCOPY);SelectObject(m,old);DeleteDC(m);
  SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(255,255,255));TextOutW(dc,20,20,L"Drag to select a region. Press Esc to cancel.",42);
  if(sel.dragging){RECT r{std::min(sel.start.x,sel.current.x),std::min(sel.start.y,sel.current.y),std::max(sel.start.x,sel.current.x),std::max(sel.start.y,sel.current.y)};HPEN pen=CreatePen(PS_SOLID,2,RGB(30,120,255));HGDIOBJ op=SelectObject(dc,pen);HGDIOBJ ob=SelectObject(dc,GetStockObject(HOLLOW_BRUSH));Rectangle(dc,r.left,r.top,r.right,r.bottom);SelectObject(dc,ob);SelectObject(dc,op);DeleteObject(pen);}EndPaint(hwnd,&ps);return 0;}
 case WM_LBUTTONDOWN:sel.start={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};sel.current=sel.start;sel.dragging=true;SetCapture(hwnd);return 0;
 case WM_MOUSEMOVE:if(sel.dragging){sel.current={GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};InvalidateRect(hwnd,nullptr,FALSE);}return 0;
 case WM_LBUTTONUP:if(sel.dragging){POINT e{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};sel.dragging=false;ReleaseCapture();int x=std::min(sel.start.x,e.x),y=std::min(sel.start.y,e.y),w=abs(e.x-sel.start.x),h=abs(e.y-sel.start.y);
  if(w>3&&h>3){HDC screen=GetDC(nullptr);HDC dest=CreateCompatibleDC(screen);HBITMAP bm=CreateCompatibleBitmap(screen,w,h);HGDIOBJ od=SelectObject(dest,bm);HDC source=CreateCompatibleDC(screen);HGDIOBJ os=SelectObject(source,sel.bg);BitBlt(dest,0,0,w,h,source,x,y,SRCCOPY);SelectObject(source,os);DeleteDC(source);SelectObject(dest,od);DeleteDC(dest);ReleaseDC(nullptr,screen);if(g_capture)DeleteObject(g_capture);g_capture=bm;g_w=w;g_h=h;status(L"Region captured.");}DestroyWindow(hwnd);}return 0;
 case WM_KEYDOWN:if(wp==VK_ESCAPE)DestroyWindow(hwnd);return 0;
 case WM_DESTROY:if(sel.bg){DeleteObject(sel.bg);sel.bg=nullptr;}return 0;
 }return DefWindowProcW(hwnd,msg,wp,lp);
}
static void capture_region(){
 sel.bg=screen_bitmap(sel.sw,sel.sh);sel.dragging=false;static bool registered=false;
 if(!registered){WNDCLASSW wc{};wc.lpfnWndProc=select_proc;wc.hInstance=g_inst;wc.lpszClassName=L"Win7SnipSelect";wc.hCursor=LoadCursor(nullptr,IDC_CROSS);RegisterClassW(&wc);registered=true;}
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
 g_inst=h;INITCOMMONCONTROLSEX ic{sizeof(ic),ICC_STANDARD_CLASSES};InitCommonControlsEx(&ic);WNDCLASSW wc{};wc.lpfnWndProc=main_proc;wc.hInstance=h;wc.hCursor=LoadCursor(nullptr,IDC_ARROW);wc.hbrBackground=(HBRUSH)(COLOR_WINDOW+1);wc.lpszClassName=L"Win7SnipMain";RegisterClassW(&wc);
 g_main=CreateWindowW(wc.lpszClassName,APP_TITLE,WS_OVERLAPPEDWINDOW|WS_VISIBLE,CW_USEDEFAULT,CW_USEDEFAULT,610,440,nullptr,nullptr,h,nullptr);if(!g_main)return 1;
 ShowWindow(g_main,show);UpdateWindow(g_main);MSG m;while(GetMessageW(&m,nullptr,0,0)>0){TranslateMessage(&m);DispatchMessageW(&m);}return (int)m.wParam;
}
