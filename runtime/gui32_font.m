/* The 64-bit fonts, text and drawing code built for 32-bit programs (see w64/w32.h). */
#import <Cocoa/Cocoa.h>
#import <CoreText/CoreText.h>
#import <QuartzCore/QuartzCore.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#define DAISY_W32 1
#include "w32heap.h"
#include "../w64/font.m"
