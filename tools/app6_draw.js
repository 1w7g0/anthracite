// Draws APP-6E symbols with milsymbol (MIT licence), for tools/app6.py:
//   node tools/app6_draw.js <list.json> <out folder>
// list: [{ file, code: 20 digits, scale: size of the sign inside the frame }]
// Writes <file>_64.png, _32 and _16, eight times that size: white where the side's colour goes, black lines.
// Setup once: in ext/app6 "npm install --ignore-scripts milsymbol@3.0.6 @resvg/resvg-js@2.6.2"
const fs = require('fs');
const path = require('path');

const modules = path.join(__dirname, '..', 'ext', 'app6', 'node_modules');
const milsymbol = require(path.join(modules, 'milsymbol'));
const { Resvg } = require(path.join(modules, '@resvg', 'resvg-js'));
const ms = milsymbol.default || milsymbol.ms || milsymbol;

const BLACK = 'rgb(0,0,0)';
const WHITE = 'rgb(255,255,255)';

// Line widths of the frame and the sign at each size, in the symbol's own units (a friendly frame is 150 x 100),
// so that lines stay whole pixels wide.
const FRAME_WIDTH = { 64: 6.5, 32: 9.5, 16: 13 };
const SIGN_WIDTH = { 64: 6, 32: 7.5, 16: 11 };

function drawSymbol(file, code, scale, size) {
    const symbol = new ms.Symbol(code.padEnd(30, '0'), {
        size: 100,
        strokeWidth: FRAME_WIDTH[size],
        fillColor: WHITE,
        frameColor: BLACK,
        iconColor: BLACK,
        hqStaffLength: 40,
    });
    if (!symbol.isValid()) {
        throw new Error('not a valid code: ' + file + ' ' + code);
    }

    // the frame comes first in the drawing, the sign after it
    const drawing = symbol.asSVG().replace(/^[\s\S]*?<svg[^>]*>/, '').replace(/<\/svg>\s*$/, '');
    const frameEnd = drawing.search(/(?<=<\/(path|circle)>)/);
    const frame = drawing.slice(0, frameEnd);
    const sign = drawing.slice(frameEnd)
        .replace(/stroke-width="[34]"/g, `stroke-width="${SIGN_WIDTH[size] / scale}"`)
        .replace(/ stroke="black" fill="black"/g, ` stroke="${BLACK}" fill="${BLACK}"`);

    // half the width of the picture: the frame, its outline and a quarter of a pixel
    const hostile = '56'.includes(code[3]);
    const unknown = '01'.includes(code[3]);
    const frameHalf = hostile ? 72 : unknown ? 70 : 75;
    const half = frameHalf + FRAME_WIDTH[size] * (hostile ? 0.75 : 0.5) + 200 / size * 0.25;

    const viewBox = `${100 - half} ${100 - half} ${2 * half} ${2 * half}`;
    const transform = `translate(100,100) scale(${scale}) translate(-100,-100)`;
    const svg = `<svg xmlns="http://www.w3.org/2000/svg" viewBox="${viewBox}">`
        + `${frame}<g transform="${transform}">${sign}</g></svg>`;
    return new Resvg(svg, {
        fitTo: { mode: 'width', value: size * 8 },
        font: { loadSystemFonts: true, defaultFontFamily: 'Arial' },
    }).render().asPng();
}

const [listFile, outFolder] = process.argv.slice(2);
fs.mkdirSync(outFolder, { recursive: true });
for (const { file, code, scale } of JSON.parse(fs.readFileSync(listFile, 'utf8'))) {
    for (const size of [64, 32, 16]) {
        fs.writeFileSync(path.join(outFolder, `${file}_${size}.png`), drawSymbol(file, code, scale, size));
    }
}
