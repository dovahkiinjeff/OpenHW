// =============================================================================
//  screenshot.c
//  - take screenshots via OpenGL
// =============================================================================
//  Copyright Relic Entertainment, Inc. All rights reserved.
//  Created 7/15/1998 by khent
// =============================================================================

#include <SDL2/SDL.h>

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"        

#include "screenshot.h"

#ifdef _WIN32
    #define WIN32_LEAN_AND_MEAN
    #include <windows.h>
#else
    #include <sys/mman.h>
#endif

#include "Debug.h"
#include "glinc.h"
#include "File.h"
#include "main.h"
#include "ModernGraphics.h"

#ifdef _WIN32
	#define sleep(x) _sleep((x) * 1000)
#else
    #include <unistd.h>
#endif

static void _ssAppendScreenshotFilename(char* savePath);


// =============================================================================


static void _ssAppendScreenshotFilename(char* savePath)
{
    FILE        *imageFile;
    char         imagePath[PATH_MAX + 1],
                 imageName[256];
                 
    time_t       now;
    struct tm    timeStruct;
    
    unsigned int attempts          =  0,
                 sleep_time_secs   =  1,
                 max_attempts_secs = 10;

    while (1) {
        time(&now);
        timeStruct = *localtime(&now);
        
        strftime(imageName, sizeof(imageName), "shot_%Y%m%d_%H%M%S_%Z.jpg", &timeStruct);

        strcpy(imagePath, savePath);
        strcat(imagePath, imageName);
        
        // unable to open filename so presumably good name to use
        if ((imageFile = fopen(imagePath, "r")) == NULL) {
            break;
        }
        
        fclose(imageFile);
        attempts++;
        sleep(sleep_time_secs);    // rapid screenshots possibly: wait and try again

        // don't try for more than the allowed time
        if (attempts > max_attempts_secs / sleep_time_secs) {
            strcpy(imageName, "most_recent_screenshot.jpg");
            break;
        }
    }

    strcat(savePath, imageName);
}


static void _ssSaveScreenshot(ubyte* buf, const char* targetFilename, unsigned width, unsigned height)
{
    char *fname;
    unsigned char *pTempLine;
    long Top, Bot, i, Size;

    fname = filePathPrepend("ScreenShots/", FF_UserSettingsPath);
    if (!fileMakeDirectory(fname))
        return;

    if (!targetFilename)
    {
        _ssAppendScreenshotFilename(fname);
    } else {
        strcat(fname, targetFilename);
    }

    fileNameReplaceSlashesInPlace(fname);

#if SS_VERBOSE_LEVEL >= 1
    dbgMessagef("Saving %dx%d screenshot to '%s'.", width, height, fname);
#endif

    // Flip buffer contents vertically due to OpenGL's origin being in the lower-left corner
    Size = width*3;
    pTempLine = (unsigned char *)malloc(Size);

    for (i = 0; i < (height / 2); i++)
    {
        Top = i;
        Bot = (height - 1) - i;

        memcpy(pTempLine, buf + (Size * Top), Size);
        memcpy(buf + (Size * Top), buf + (Size * Bot), Size);
        memcpy(buf + (Size * Bot), pTempLine, Size);
    }
    free(pTempLine);

    stbi_write_jpg(fname, width, height, 3, buf, 100);
}


static void ssCompletedFrame(unsigned char *pixels, unsigned width, unsigned height, void *user)
{
    if (pixels) _ssSaveScreenshot(pixels, (const char *)user, width, height);
    free(user);
}

void ssTakeScreenshot(const char* filename)
{
    if (hwModernGraphicsGetGraphicsApi() == HW_MODERN_API_VULKAN)
    {
        char *savedName = NULL;
        if (filename)
        {
            savedName = (char *)malloc(strlen(filename) + 1);
            if (!savedName) return;
            strcpy(savedName, filename);
        }
        if (!hwModernGraphicsRequestFrameCapture(ssCompletedFrame, savedName)) free(savedName);
        return;
    }
    ubyte* screenshot_buffer =
#ifdef _WIN32
        (void *)VirtualAlloc(NULL, 3 * MAIN_WindowWidth * MAIN_WindowHeight,  // 3 = RGB
            MEM_COMMIT, PAGE_READWRITE);
#else
        mmap(NULL, 3 * MAIN_WindowWidth * MAIN_WindowHeight,
            PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
#endif

    if (screenshot_buffer != NULL)
    {
        int result = 0;
        
        glReadPixels(0, 0, MAIN_WindowWidth, MAIN_WindowHeight,
            GL_RGB, GL_UNSIGNED_BYTE, screenshot_buffer);
            
        _ssSaveScreenshot(screenshot_buffer, filename, MAIN_WindowWidth, MAIN_WindowHeight);

#ifdef _WIN32
        result = VirtualFree(screenshot_buffer, 0, MEM_RELEASE);
        dbgAssertOrIgnore(result);
#else
        result = munmap(screenshot_buffer, 3*MAIN_WindowWidth*MAIN_WindowHeight);
        dbgAssertOrIgnore(result != -1);
#endif
    }
}
