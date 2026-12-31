# Docs

**Help > Docs** opens this manual. It works offline.

## Finding an article

- Search matches titles, headings and text. For example, `Input.GetKeyDown` finds the method. Choose a result to jump to the passage. **Escape** clears the search.
- **Back** and **Forward** go through the pages you visited. **Previous** and **Next** follow the order of the topics list.
- Drag the divider to resize the topics list, or choose **Hide topics**. In a narrow panel, **Search & topics** opens it.

The editor remembers your page, scroll position and open categories with the project.

## Asking Ember

Select text and choose **Add to Chat** to quote it in your draft. **Ask Ember** also opens the chat. Nothing is sent until you press Send. Code samples have a copy button.

[Ember](Ember.md) also searches this manual by itself and lists the pages it used below each reply. Searching is local. When you send a message, your provider may receive matching excerpts.

## Adding articles

The manual is the `Resources/Docs` folder of the engine source. A folder becomes a category.

- Write Markdown in English with one level-one heading as the title. Lower headings become searchable sections.
- Link to other pages with a relative path and an optional heading anchor, for example `Scene.md#gizmos`. Keep images inside the manual folder.

Build the engine to copy the pages beside the editor, then restart it.

[Ember](Ember.md) · [About](About.md)
