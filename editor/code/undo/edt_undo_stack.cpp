/**********************************************************************************/
/* Wmoge game engine                                                              */
/* Available at github https://github.com/EgorOrachyov/wmoge                      */
/**********************************************************************************/
/* MIT License                                                                    */
/*                                                                                */
/* Copyright (c) 2023 Egor Orachyov                                               */
/*                                                                                */
/* Permission is hereby granted, free of charge, to any person obtaining a copy   */
/* of this software and associated documentation files (the "Software"), to deal  */
/* in the Software without restriction, including without limitation the rights   */
/* to use, copy, modify, merge, publish, distribute, sublicense, and/or sell      */
/* copies of the Software, and to permit persons to whom the Software is          */
/* furnished to do so, subject to the following conditions:                       */
/*                                                                                */
/* The above copyright notice and this permission notice shall be included in all */
/* copies or substantial portions of the Software.                                */
/*                                                                                */
/* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR     */
/* IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,       */
/* FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE    */
/* AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER         */
/* LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,  */
/* OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE  */
/* SOFTWARE.                                                                      */
/**********************************************************************************/

#include "edt_undo_stack.hpp"

namespace wmoge {

    void EdtUndoStack::add(Ref<EdtUndo> command) {
        m_redo_history.clear();
        m_undo_history.push_back(std::move(command));
        if (m_undo_history.size() > m_max_history) {
            m_undo_history.pop_front();
        }
    }

    void EdtUndoStack::undo(int n) {
        for (int i = 0; i < n && !m_undo_history.empty(); i++) {
            Ref<EdtUndo> commad = m_undo_history.back();
            commad->undo();
            m_undo_history.pop_back();
            if (commad->can_redo()) {
                m_redo_history.push_front(commad);
            } else {
                m_redo_history.clear();
            }
        }
    }

    void EdtUndoStack::redo(int n) {
        for (int i = 0; i < n && !m_redo_history.empty(); i++) {
            Ref<EdtUndo> commad = m_redo_history.front();
            commad->redo();
            m_redo_history.pop_front();
            m_undo_history.push_back(commad);
        }
    }

    void EdtUndoStack::clear() {
        m_redo_history.clear();
        m_undo_history.clear();
    }

}// namespace wmoge