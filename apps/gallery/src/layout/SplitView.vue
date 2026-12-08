<!--
    SPDX-FileCopyrightText: Copyright 2024 Siradel
    SPDX-License-Identifier: MIT
-->

<template>
    <!--
        Narrow portrait screens: stacked, viewer at the bottom.
        Wide or landscape screens: side by side, text on the left.
    -->
    <div class="flex flex-col split:flex-row items-stretch gap-xl">
        <div
            class="flex-none h-[min(50%,20rem)] split:h-auto split:w-[max(25%,min(400px,40%))] relative"
        >
            <div class="absolute inset-0 overflow-auto pe-2">
                <slot name="left" />
            </div>
        </div>
        <div class="flex-1 min-h-0 relative">
            <div class="absolute inset-0 rounded-md overflow-clip">
                <slot name="right" />
            </div>
        </div>
    </div>
</template>
