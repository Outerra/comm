/* ***** BEGIN LICENSE BLOCK *****
 * Version: MPL 1.1/GPL 2.0/LGPL 2.1
 *
 * The contents of this file are subject to the Mozilla Public License Version
 * 1.1 (the "License"); you may not use this file except in compliance with
 * the License. You may obtain a copy of the License at
 * http://www.mozilla.org/MPL/
 *
 * Software distributed under the License is distributed on an "AS IS" basis,
 * WITHOUT WARRANTY OF ANY KIND, either express or implied. See the License
 * for the specific language governing rights and limitations under the
 * License.
 *
 * The Original Code is COID/comm module.
 *
 * The Initial Developer of the Original Code is
 * PosAm.
 * Portions created by the Initial Developer are Copyright (C) 2003
 * the Initial Developer. All Rights Reserved.
 *
 * Contributor(s):
 * Brano Kemen
 *
 * Alternatively, the contents of this file may be used under the terms of
 * either the GNU General Public License Version 2 or later (the "GPL"), or
 * the GNU Lesser General Public License Version 2.1 or later (the "LGPL"),
 * in which case the provisions of the GPL or the LGPL are applicable instead
 * of those above. If you wish to allow use of your version of this file only
 * under the terms of either the GPL or the LGPL, and not to allow others to
 * use your version of this file under the terms of the MPL, indicate your
 * decision by deleting the provisions above and replace them with the notice
 * and other provisions required by the GPL or the LGPL. If you do not delete
 * the provisions above, a recipient may use your version of this file under
 * the terms of any one of the MPL, the GPL or the LGPL.
 *
 * ***** END LICENSE BLOCK ***** */

#include "dir.h"


#ifdef SYSTYPE_MSVC

#include <direct.h>
#include <io.h>
#include <errno.h>

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

extern "C" {
    int __stdcall GetUserProfileDirectoryA(void*, char*, ulong*);

#pragma comment(lib, "userenv.lib")
#pragma comment(lib, "advapi32.lib")
}

COID_NAMESPACE_BEGIN

////////////////////////////////////////////////////////////////////////////////

bool is_unc_path(const coid::token& path) { return path.begins_with("\\\\"_T) || path.begins_with("//"_T); };


////////////////////////////////////////////////////////////////////////////////
directory::~directory()
{
    close();
}

////////////////////////////////////////////////////////////////////////////////
directory::directory()
{
    _handle = -1;
}

////////////////////////////////////////////////////////////////////////////////
char directory::separator() { return '\\'; }
const char* directory::separator_str() { return "\\"; }

////////////////////////////////////////////////////////////////////////////////
opcd directory::open(const token& path, const token& filter)
{
    close();

    _pattern = path;
    char end = _pattern.last_char();
    bool drive = _pattern.len() > 1 && _pattern.len() <= 3 && _pattern.nth_char(1) == ':';

    if (drive) {
        //just a drive letter, needs to have backshlash
        if (end != '\\' && end != '/') {
            end = '\\';
            _pattern << end;
        }
    }
    else {
        if (_pattern.is_empty()) {
            _pattern = ".\\";
        }
        else if (end == '\\' || end == '/') {
            _pattern.resize(-1);
        }
        else {
            //find last separator char to use
            end = '\\';
            const char* pe = _pattern.ptre();
            const char* pb = _pattern.ptr();
            while (pe > pb) {
                --pe;
                if (*pe == '\\' || *pe == '/') {
                    end = *pe;
                    break;
                }
            }
            if (!end)
                end = '\\';
        }
    }

    if (_pattern.is_empty())
        _pattern << '.';

    if (_stat64(_pattern.c_str(), &_st) != 0 || (_st.st_mode & _S_IFDIR) == 0)
        return ersFAILED;

    if (!drive)
        _pattern << end;

    _curpath = _pattern;
    _baselen = _curpath.len();
    _pattern << (filter ? filter : token("*"));

    return 0;
}

////////////////////////////////////////////////////////////////////////////////
void directory::close()
{
    if (_handle != -1)
        _findclose(_handle);
    _handle = -1;
}

////////////////////////////////////////////////////////////////////////////////
bool directory::is_entry_open() const
{
    return _handle != -1;
}

////////////////////////////////////////////////////////////////////////////////
bool directory::is_entry_directory() const
{
    return (_S_IFDIR & _st.st_mode) != 0;
}

////////////////////////////////////////////////////////////////////////////////
bool directory::is_entry_subdirectory() const
{
    if (!is_entry_directory()) return false;

    token name = get_last_file_name_token();
    return name != CURRENT_DIR_SEGMENT && name != PARENT_DIR_SEGMENT;
}

////////////////////////////////////////////////////////////////////////////////
bool directory::is_entry_regular() const
{
    return (_S_IFREG & _st.st_mode) != 0;
}

////////////////////////////////////////////////////////////////////////////////
// a junction or a symlink, not the other reparse points (cloud files, deduplicated files)
static bool has_link_reparse_tag(const char* path)
{
    WIN32_FIND_DATAA data;
    HANDLE h = FindFirstFileA(path, &data);
    if (h == INVALID_HANDLE_VALUE)
        return false;

    FindClose(h);

    return data.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT || data.dwReserved0 == IO_REPARSE_TAG_SYMLINK;
}

////////////////////////////////////////////////////////////////////////////////
bool directory::is_entry_link() const
{
    // the listing gives the reparse point attribute, not the reparse tag
    return (_attrib & FILE_ATTRIBUTE_REPARSE_POINT) != 0 && has_link_reparse_tag(_curpath.c_str());
}

////////////////////////////////////////////////////////////////////////////////
bool directory::is_directory(ushort mode)
{
    return (_S_IFDIR & mode) != 0;
}

////////////////////////////////////////////////////////////////////////////////
bool directory::is_regular(ushort mode)
{
    return (_S_IFREG & mode) != 0;
}

////////////////////////////////////////////////////////////////////////////////
int directory::is_valid(zstring arg)
{
    uint v = GetFileAttributes(no_trail_sep(arg));
    return v != INVALID_FILE_ATTRIBUTES
        ? ((v & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_DEVICE)) == 0 ? 1 : 2)
        : 0;
}

////////////////////////////////////////////////////////////////////////////////
bool directory::is_valid_file(zstring arg)
{
    uint v = GetFileAttributes(arg.c_str());
    if (v == INVALID_FILE_ATTRIBUTES)
        return false;

    return (v & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_DEVICE)) == 0;
}

////////////////////////////////////////////////////////////////////////////////
bool directory::is_link(const token& path)
{
    const uint tlen = path.len();
    if (tlen > 1 && tlen <= 3 && path[1] == ':')
        return false;   // a drive root

    charstr buf(STACK_STRING(tlen + 1));
    buf = path;
    treat_trailing_separator(buf, 0);
    const char* p = buf.c_str();

    uint v = GetFileAttributesA(p);
    if (v == INVALID_FILE_ATTRIBUTES || (v & FILE_ATTRIBUTE_REPARSE_POINT) == 0)
        return false;

    return has_link_reparse_tag(p);
}

////////////////////////////////////////////////////////////////////////////////
bool directory::is_valid_dir(const char* arg)
{
    uint v = GetFileAttributes(arg);
    if (v == INVALID_FILE_ATTRIBUTES)
        return false;

    return (v & FILE_ATTRIBUTE_DIRECTORY) != 0;
}

////////////////////////////////////////////////////////////////////////////////
bool directory::subpath(token root, token& path)
{
    while (root && path) {
        token r = root.cut_left_group(DIR_SEPARATORS);
        token p = path.cut_left_group(DIR_SEPARATORS);

        //was compacted?
        DASSERT_RET(r != ".."_T && p != ".."_T && r != '.' && p != '.', false);

        if (!r.cmpeqi(p)) {
            path._ptr = p._ptr;
            return false;
        }
    }

    return root.is_empty();
}

////////////////////////////////////////////////////////////////////////////////
opcd directory::mkdir(zstring name, uint mode)
{
    const char* p = no_trail_sep(name);

#ifdef SYSTYPE_WIN
    if (p[0] && p[1] == ':' && p[2] == 0)
        return 0;
#endif

    if (!_mkdir(p))  return 0;
    if (errno == EEXIST)  return 0;
    return ersFAILED;
}

////////////////////////////////////////////////////////////////////////////////
opcd directory::move_file(zstring src, zstring dst, bool replace_existing)
{
    const DWORD flags = MOVEFILE_COPY_ALLOWED | (replace_existing ? MOVEFILE_REPLACE_EXISTING : 0);
    return MoveFileEx(src.c_str(), dst.c_str(), flags) ? ersNOERR : ersIO_ERROR;
}

////////////////////////////////////////////////////////////////////////////////
charstr directory::get_cwd()
{
    charstr buf;
    uint size = MAX_PATH;

    while (size < 1024 && !::_getcwd(buf.get_buf(size - 1), size))
    {
        size <<= 1;
        buf.reset();
    }
    buf.correct_size();

    treat_trailing_separator(buf, separator());
    return buf;
}

////////////////////////////////////////////////////////////////////////////////
charstr directory::get_program_path()
{
    charstr buf;
    uint size = MAX_PATH, asize;

    while (size < 1024 && size == (asize = GetModuleFileNameA(0, buf.get_buf(size - 1), size)))
    {
        size <<= 1;
        buf.reset();
    }

    buf.resize(asize);
    compact_path(buf);

    return buf;
}

////////////////////////////////////////////////////////////////////////////////
uints directory::get_module_path_func(const void* fn, charstr& dst, bool append)
{
    charstr buf;
    HMODULE hm = NULL;

    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)fn, &hm)) {
        GetModuleFileNameA(hm, append ? dst.get_append_buf(MAX_PATH) : dst.get_buf(MAX_PATH), MAX_PATH);
        dst.correct_size();
    }

    return reinterpret_cast<uints>(hm);
}

////////////////////////////////////////////////////////////////////////////////
uints directory::get_module_handle_func(const void* fn)
{
    HMODULE hm = NULL;

    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)fn, &hm))
        return reinterpret_cast<uints>(hm);

    return 0;
}

////////////////////////////////////////////////////////////////////////////////
charstr directory::get_tmp_dir()
{
    charstr buf;
    GetTempPathA(MAX_PATH, buf.get_buf(MAX_PATH));

    buf.correct_size();
    return buf;
}

////////////////////////////////////////////////////////////////////////////////
int directory::chdir(zstring name)
{
    return ::_chdir(no_trail_sep(name));
}

////////////////////////////////////////////////////////////////////////////////
const directory::xstat* directory::next()
{
    _finddata_t dir;

    if (_handle == -1)
    {
        _handle = _findfirst(_pattern.c_str(), &dir);
        if (_handle == -1)
            return 0;
    }
    else
    {
        if (0 != _findnext(_handle, &dir))
            return 0;
    }

    _curpath.resize(_baselen);
    _curpath << token::from_cstring(dir.name);
    _attrib = dir.attrib;
    if (_stat64(_curpath.c_str(), &_st) == 0)
        return &_st;

    return next();
}

////////////////////////////////////////////////////////////////////////////////
charstr directory::get_home_dir()
{
    charstr path;
    ulong psize = MAX_PATH;
    path.get_buf(psize);

    void* hToken = 0;
    if (!OpenProcessToken(GetCurrentProcess(), 0x0008/*TOKEN_QUERY*/, &hToken))
        return path;

    if (!GetUserProfileDirectoryA(hToken, (char*)path.ptr(), &psize))
        return path;

    CloseHandle(hToken);

    path.correct_size();
    treat_trailing_separator(path, separator());
    return path;
}

////////////////////////////////////////////////////////////////////////////////
opcd directory::truncate(zstring fname, uint64 size)
{
    void* handle = CreateFile(no_trail_sep(fname), GENERIC_WRITE, FILE_SHARE_READ, 0,
        OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);

    if (handle == INVALID_HANDLE_VALUE)
        return ersIO_ERROR;

    LARGE_INTEGER fs;
    fs.QuadPart = size;

    BOOL r = SetFilePointerEx(handle, fs, 0, FILE_BEGIN);
    if (r) r = SetEndOfFile(handle);

    CloseHandle(handle);

    return r ? ersNOERR : ersFAILED;
}

////////////////////////////////////////////////////////////////////////////////
static void timet_to_filetime(timet t, FILETIME* ft)
{
    uint64 ftx = (t.t * 10000000ULL) + 116444736000000000;

    ft->dwHighDateTime = uint32(ftx >> 32);
    ft->dwLowDateTime = uint32(ftx);
    /*
        struct tm tm;
        _gmtime64_s(&tm, &t.t);

        SYSTEMTIME systime;
        systime.wYear = 1900 + tm.tm_year;
        systime.wMonth = 1 + tm.tm_mon;
        systime.wDayOfWeek = 0;
        systime.wDay = tm.tm_mday;
        systime.wHour = tm.tm_hour;
        systime.wMinute = tm.tm_min;
        systime.wSecond = tm.tm_sec;
        systime.wMilliseconds = 0;

        SystemTimeToFileTime(&systime, ft);*/
}

////////////////////////////////////////////////////////////////////////////////
static void filetime_to_timet(const FILETIME& ft, time_t* t)
{
    //it is not safe to just make reinterpret cast because FILETIME struct is 32bit aligned
    ULARGE_INTEGER uint64_union;
    uint64_union.LowPart = ft.dwLowDateTime;
    uint64_union.HighPart = ft.dwHighDateTime;

    *t = (uint64_union.QuadPart / 10000000ULL - 11644473600ULL);
}

////////////////////////////////////////////////////////////////////////////////
opcd directory::set_file_times(zstring fname, timet actime, timet modtime, timet crtime)
{
    FILETIME ftacc, ftmod, ftcre;

    if (actime) timet_to_filetime(actime, &ftacc);
    if (modtime) timet_to_filetime(modtime, &ftmod);
    if (crtime) timet_to_filetime(crtime, &ftcre);

    HANDLE h = CreateFile(fname.c_str(), GENERIC_WRITE, FILE_SHARE_READ, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE)
        return ersIO_ERROR;

    BOOL r = SetFileTime(h, crtime ? &ftcre : NULL, actime ? &ftacc : NULL, modtime ? &ftmod : NULL);

    CloseHandle(h);

    return r ? ersNOERR : ersFAILED;
}

////////////////////////////////////////////////////////////////////////////////
void directory::find_files(
    const token& path,
    const token& extension,
    bool recursive,
    bool return_also_folders,
    const coid::function<void(const find_result& file_info)>& fn)
{
    //*** constant that needs to be constructed just once

    //*** allocate memory that will be reused
    WIN32_FIND_DATA win32_file;
    find_result result;
    coid::charstr buffer = path;

    //*** init search using wildcard
    append_path(buffer, "*");
    HANDLE hFind = FindFirstFileExA(buffer.c_str(), FindExInfoBasic, &win32_file, FindExSearchNameMatch, NULL, 0);

    if (hFind == INVALID_HANDLE_VALUE)
        return;

    do
    {
        const coid::token name(win32_file.cFileName);

        if (name == CURRENT_DIR_SEGMENT || name == PARENT_DIR_SEGMENT)
            continue;

        const bool this_is_folder = (win32_file.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;

        if ((!this_is_folder && name.ends_with(extension)) || (return_also_folders && this_is_folder))
        {
            buffer.resize(path.len());
            append_path(buffer, name);

            result._path = buffer;
            result._flags = win32_file.dwFileAttributes;
            result._size = uint64(win32_file.nFileSizeHigh) << 32 | win32_file.nFileSizeLow;
            filetime_to_timet(win32_file.ftLastWriteTime, &result._last_modified);
            fn(result);
        }

        if (recursive && this_is_folder)
        {
            if (!return_also_folders)
            {
                //*** the append hasn`t been done yet in this case
                buffer.resize(path.len());
                append_path(buffer, name);
            }

            find_files(buffer, extension, recursive, return_also_folders, fn);
        }

    }
    while (FindNextFileA(hFind, &win32_file) != 0);

    //the reason that FindNextFile returned 0 must be that there are no more files
    DASSERT(GetLastError() == ERROR_NO_MORE_FILES);
}

////////////////////////////////////////////////////////////////////////////////
bool directory::is_directory_empty(const coid::token& directory_path)
{
    THREAD_LOCAL_SINGLETON_DEF(coid::charstr) buffer_singleton;
    coid::charstr& buf = *buffer_singleton;
    buf = directory_path;
    if (!is_separator(buf.last_char()))
    {
        buf << DIR_SEPARATOR_STRING << "*"_T;
    }

    buf << "*"_T;

    WIN32_FIND_DATA win32_file;
    HANDLE find_handle = INVALID_HANDLE_VALUE;

    find_handle = FindFirstFile(buf.c_str(), &win32_file);
    if (find_handle == INVALID_HANDLE_VALUE)
    {
        return false;
    }

    bool result = true;
    do {
        coid::token file_name(win32_file.cFileName);

        if (!file_name.cmpeqi(CURRENT_DIR_SEGMENT) && !file_name.cmpeqi(PARENT_DIR_SEGMENT))
        {
            result = false;
            break;
        }
    } while (FindNextFile(find_handle, &win32_file) != 0);

    FindClose(find_handle);

    return result;
}

////////////////////////////////////////////////////////////////////////////////
bool directory::is_directory_writable(const coid::token& directory_path)
{
    coid::token_literal probe_name = "probe.tst"_T;
    coid::charstr probe_path(STACK_STRING(directory_path.len() + probe_name.len() + 2));  //< + 2 because of zero terinator and one '/'

    probe_path = directory_path;
    treat_trailing_separator(probe_path, '/');
    probe_path << probe_name;

    HANDLE h = CreateFile(probe_path.c_str(), GENERIC_WRITE, 0, 0, CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_DELETE_ON_CLOSE, 0);

    if (h != INVALID_HANDLE_VALUE) 
    {
        CloseHandle(h);

        return true;
    }
    
    return false;

}

////////////////////////////////////////////////////////////////////////////////
directory::verify_path_syntax_result_enum directory::verify_path_syntax(const coid::token& path)
{
    if (path.is_empty())
    {
        return verify_path_syntax_result_enum::invalid;
    }

    coid::token cut;
    token tok = path;

    const uint tlen = tok.len();

    //a unc path, \\server\share\..., is absolute as well, but carries no drive letter
    const bool is_unc = tlen >= 2 && is_unc_path(tok);
    const bool is_abosolute = is_unc || (tlen >= 2 && tok[1] == ':');
    const bool lastsep = is_separator(tok.last_char());

    if (is_unc)
    {
        tok.shift_start(2);

        //the server is mandatory, a bare "\\\\" prefix is not a path
        const coid::token server = tok.cut_left_group(DIR_SEPARATORS, coid::token::cut_trait_remove_sep_all_default_full());
        if (!is_valid_name(server))
        {
            return verify_path_syntax_result_enum::invalid;
        }

        // only the server is in the path
        if (tok.is_empty())
        {
            return verify_path_syntax_result_enum::valid_absolue_directory_path;
        }

        const coid::token share = tok.cut_left_group(DIR_SEPARATORS, coid::token::cut_trait_remove_sep_all_default_full());
        if (!is_valid_name(share))
        {
            return verify_path_syntax_result_enum::invalid;
        }

        // only the server and the share are in the path, a share is a directory
        if (tok.is_empty())
        {
            return verify_path_syntax_result_enum::valid_absolue_directory_path;
        }
    }
    else if (is_abosolute)
    {
        coid::token cut = tok.cut_left_group(DIR_SEPARATORS);
        const char drive_char = cut.first_char();
        if (cut.len() != 2 || ((drive_char < 'c' || drive_char > 'z') &&
            (drive_char < 'C' || drive_char > 'Z')))
        {
            return verify_path_syntax_result_enum::invalid;
        }

        // only drive is in the path
        if (tok.is_empty())
        {
            return verify_path_syntax_result_enum::valid_absolue_directory_path;
    }
    }

    cut = tok;

    while (cut.is_set())
    {
        cut = tok.cut_left_group(DIR_SEPARATORS, coid::token::cut_trait_remove_sep_all_default_empty());

        if (cut.is_set() && !cut.cmpeq(CURRENT_DIR_SEGMENT) && !cut.cmpeq(PARENT_DIR_SEGMENT) && !is_valid_name(cut))
        {
            return verify_path_syntax_result_enum::invalid;
        }
    }

    if (lastsep)
    {
        return is_abosolute ? verify_path_syntax_result_enum::valid_absolue_directory_path : verify_path_syntax_result_enum::valid_relative_directory_path;
    }
    else
    {
        if (!is_valid_name(tok))
        {
            return verify_path_syntax_result_enum::invalid;
        }

        return is_abosolute ? verify_path_syntax_result_enum::valid_absolute_file_path : verify_path_syntax_result_enum::valid_relative_file_path;
    }
}

COID_NAMESPACE_END


#endif //SYSTYPE_MSVC
