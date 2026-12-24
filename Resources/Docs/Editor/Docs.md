# Docs

**Help > Docs** opens the offline manual. F1 uses the focused window. In the Code Editor it looks for a C# type or member under the cursor. A focused running Game keeps F1 for gameplay.

## Finding an article

Search matches names, headings and article text. For example, `Input.GetKeyDown` takes you to the key press method. Select a result to reveal the passage and its matches. Escape clears a focused search. Drag the divider to adjust the topics list. **Hide topics** gives the article more space.

**Back** and **Forward** retrace visited pages. **Previous** and **Next** browse in sidebar order. Click the category above an article to jump to a sibling page. In a narrow dock, **Search & topics** opens the navigation panel. The editor remembers your article, scroll position and expanded categories with the project settings.

## Asking Ember

Select text and choose **Add to Chat** to quote it in the current draft. **Ask Ember** adds your selection to the same draft and opens Ember. Edit the draft before sending. Copy a code sample with the button on its code block.

[Ember](Ember.md) also searches the local manual while this window is closed. Clicking a source below a reply reopens the corresponding section. Search and reading are local. When you send a message, the selected provider may receive matching excerpts.

## Adding articles

Place English Markdown under `Resources/Docs`. A folder creates a category. Use one level-one heading for the title and lower-level headings for searchable sections. Link to a relative Markdown path and an optional lowercase, hyphenated heading anchor. Keep images inside the manual folder. Rebuild to copy source resources beside the editor, then restart the editor to refresh the index.
