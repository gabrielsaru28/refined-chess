/*
 * Runs the engine search off the main thread.
 * Messages in:  { type: 'think', id, moves, level, hintMs, seed }  |  { type: 'newgame' }
 * Messages out: { type: 'info', id, ...iteration }  |  { type: 'done', id, move, book }
 */
importScripts('refined.js');

let currentId = 0;

const ready = createRefined({
    onIter: info => postMessage(Object.assign({ type: 'info', id: currentId }, info)),
}).then(M => {
    M._w_init_search();
    return {
        think: M.cwrap('w_think', 'string', ['string', 'number', 'number', 'number']),
        usedBook: M.cwrap('w_used_book', 'number', []),
        newGame: M.cwrap('w_engine_new_game', null, []),
    };
});

onmessage = async e => {
    const api = await ready;
    const d = e.data;
    if (d.type === 'newgame') {
        api.newGame();
    } else if (d.type === 'think') {
        currentId = d.id;
        const move = api.think(d.moves, d.level, d.hintMs || 0, d.seed >>> 0);
        postMessage({ type: 'done', id: d.id, move, book: api.usedBook() === 1 });
    }
};
