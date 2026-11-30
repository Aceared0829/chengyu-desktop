// SPDX-License-Identifier: LGPL-2.0-or-later

.pragma library

function equal(left, right) {
    if (left === right) {
        return true
    }
    if (left == null || right == null) {
        return false
    }
    const leftList = typeof left === "object" && typeof left.length === "number"
    const rightList = typeof right === "object" && typeof right.length === "number"
    if (leftList || rightList) {
        return leftList && rightList && left.length === right.length
            && Array.from(left).every((value, index) => equal(value, right[index]))
    }
    return String(left) === String(right)
}
