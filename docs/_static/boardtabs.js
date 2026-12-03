/* boardtabs.js: keep every per-board tab set on the same board.
 *
 * Choosing a board in one tab set checks it in all the others on the
 * page and remembers it, so the next page opens on that board as well.
 * The tabs work without this file (pure CSS); failure here is silent. */
(function () {
  "use strict";

  var KEY = "moon-docs-board";

  function select(board) {
    var inputs = document.querySelectorAll(
      '.board-tabs > input[data-board="' + board + '"]');
    for (var i = 0; i < inputs.length; i++) {
      inputs[i].checked = true;
    }
  }

  document.addEventListener("change", function (ev) {
    var t = ev.target;
    if (!t || !t.matches || !t.matches(".board-tabs > input[data-board]")) {
      return;
    }
    select(t.dataset.board);
    try {
      window.localStorage.setItem(KEY, t.dataset.board);
    } catch (e) {
      /* storage denied: the choice still syncs on this page */
    }
  });

  function restore() {
    try {
      var saved = window.localStorage.getItem(KEY);
      if (saved) {
        select(saved);
      }
    } catch (e) {
      /* storage denied: every tab set opens on its first board */
    }
  }

  if (document.readyState === "loading") {
    document.addEventListener("DOMContentLoaded", restore);
  } else {
    restore();
  }
})();
