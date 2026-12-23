R"api(
(function(root, db, global) {
    "use strict";
    function constant(value) {
        return function() { return value; };
    }
    function list(records) {
        return {
            getCount : function() { return records.length; },
            getData : function(i) { return records[i] || null; },
            getDataFromId : function(id) {
                for (var n = 0; n < records.length; n++)
                    if (records[n] && records[n].getId() === id)
                        return records[n];
                return null;
            }
        };
    }
    function command(row, i) {
        return {
            getId : constant(i),
            getName : constant(row[0]),
            getCommandActionType : constant(row[1]),
            getCommandVisibleType : constant(row[2])
        };
    }
    var menus = db.menus.map(function(rows) { return list(rows.map(command)); });
    var textStyles = Object.create(null);
    db.styles.forEach(function(r) {
        textStyles[r[0]] = {
            getFont : constant({getId : constant(r[1]), getSize : constant(16)}),
            getColor : constant(r[2]),
            getOption : constant(r[3]),
            getUIImage : function() { return r[4] < 65536 ? image(r[5] + 18, r[4]) : null; }
        };
    });
    if (db.styles.length)
        root.queryTextUI = function(key) {
            if (!textStyles[key])
                throw Error("Unknown TextUI " + key);
            return textStyles[key];
        };
    var base = {};
    if (menus.length)
        base.getCommandLayoutList = function(group) {
            if (!menus[group])
                throw RangeError("CommandLayoutType");
            return menus[group];
        };
    function info(row) {
        var custom = row[6] ? Function("return (" + row[6] + "\n)")() : {};
        return {
            getId : constant(row[0]),
            getName : constant(row[1]),
            getDescription : constant(row[2]),
            getMapWidth : constant(row[3]),
            getMapHeight : constant(row[4]),
            getPlayerTurnMusicHandle : function() { return resource(row[15]); },
            getEnemyTurnMusicHandle : function() { return resource(row[16]); },
            getAllyTurnMusicHandle : function() { return resource(row[17]); },
            getBattleSetupMusicHandle : function() { return resource(row[18]); },
            getChapterNumber : constant(row[5]),
            custom : custom,
            getReinforcementPosCount : constant(0),
            getMapType : constant(row[7]),
            isBattleSetupScreenDisplayable : constant(!!row[8]),
            isMapScroll : constant(!!row[9]),
            getSortieMaxCount : constant(row[10].length / 2),
            getSortiePosX : function(i) { return row[10][i * 2]; },
            getSortiePosY : function(i) { return row[10][i * 2 + 1]; }
        };
    }
    var allMaps = list(db.maps.map(info));
    if (db.maps.length)
        base.getMapInfoList = constant(allMaps);
    if (menus.length || db.maps.length)
        root.getBaseData = constant(base);
    var active = null, setup = true, finished = false;
    var current = allMaps.getDataFromId(db.start);
    function createSimulator() {
        var settings = {}, indices = [], distances = [];
        function range(x, y, min, max) {
            if (!current)
                throw Error("No selected map");
            var w = current.getMapWidth(), h = current.getMapHeight();
            if (x < 0 || y < 0 || x >= w || y >= h || min < 0 || max < min)
                throw RangeError("Simulation range");
            indices = [];
            distances = [];
            for (var row = 0; row < h; row++) {
                for (var col = 0; col < w; col++) {
                    var cost = Math.abs(x - col) + Math.abs(y - row);
                    var i = row * w + col;
                    if (cost >= min && cost <= max) {
                        indices.push(i);
                        distances[i] = cost;
                    }
                }
            }
        }
        return {
            disableRestrictedPass : function() { settings.restricted = false; },
            disableMapUnit : function() { settings.units = false; },
            disableTerrain : function() { settings.terrain = false; },
            disableMove : function() { settings.move = false; },
            startSimulation : function(
                unit,
                mov) { range(unit.getMapX(), unit.getMapY(), 0, settings.move === false ? 0 : mov); },
            startSimulationRange : range,
            getSimulationIndexArray : function() { return indices.slice(); },
            getSimulationMovePoint : function(
                i) { return distances[i] === undefined ? -1 : distances[i]; }
        };
    }
    var session = {
        createMapSimulator : createSimulator,
        getCurrentMapInfo : function() { return current; }
    };
    function property(object, key, value) {
        object["get" + key] = function() { return value; };
        object["set" + key] = function(v) { value = v; };
    }
    ["MapCursorX", "MapCursorY", "ScrollPixelX", "ScrollPixelY", "MapBoundaryValue", "TurnCount",
     "TurnType"]
        .forEach(function(k) { property(session, k, 0); });
    root.getCurrentSession = function() { return setup && current ? session : active; };
    function decorations() {
        var definitions = Object.create(null);
        return function(type) {
            var key = String(type), commands = null, api = {};
            api.beginDecoration = function() { commands = []; };
            api.endDecoration = function() {
                if (!commands)
                    throw Error("Missing beginDecoration");
                definitions[key] = commands;
                commands = null;
            };
            ["setCounterMax", "setFillColor", "setLargeSize", "setStrokeInfo", "addEllipse", "addGauge",
             "addHp", "addRectangle", "addObjectType"]
                .forEach(function(name) {
                    api[name] = function() {
                        if (!commands)
                            throw Error("Inactive decoration");
                        commands.push([ name, Array.prototype.slice.call(arguments) ]);
                    };
                });
            return api;
        };
    }
    root.getHpDecoration = decorations();
    root.getSymbolDecoration = decorations();
    root.getIconDecoration = decorations();
    var frame = 0, env = Object.create(null);
    var meta = {
        global : {},
        getPlayTime : function() { return Math.floor(frame / 60); },
        getDefaultEnvironmentValue : function(k) { return k in env ? env[k] : 0; },
        setDefaultEnvironmentValue : function(k, v) { env[k] = v; }
    };
    property(meta, "Gold", 0);
    property(meta, "Bonus", 0);
    property(meta, "Difficulty", null);
    root.getMetaSession = constant(meta);
    var external = {};
    property(external, "GameClearPoint", 0);
    root.getExternalData = constant(external);
    var slots = [], interruption = null;
    root.getLoadSaveManager = constant({
        setTemporaryInterruptionData : function(
            type, id,
            extra) { interruption = {scene : type, map : id, custom : extra, frame : frame}; },
        saveInterruptionFile : function(type, id, extra) {
            this.setTemporaryInterruptionData(type, id, extra);
            db.interruption(1);
        },
        loadInterruptionFile : function() { db.interruption(2); },
        getTemporaryInterruptionData : function() { return interruption; },
        getSaveFileCount : function() { return slots.length; }
    });
    property(root, "EventSkipMode", false);
    root.isEventSkipMode = root.getEventSkipMode;
    // ExtraControl enumerates the optional dictionaries exposed to the game.
    ["CharacterDictionary", "WordDictionary", "GalleryDictionary", "MediaDictionary",
     "RecollectionEvent"]
        .forEach(function(key) { base["get" + key + "List"] = constant(list(db[key] || [])); });
    var gfx =
        "mapchip charchip face icon motion effect weapon bow thumbnail battleback eventback screenback worldmap eventstill charillust picture"
            .split(" ");
    var ui =
        "menuwindow textwindow title number bignumber gauge line risecursor mapcursor pagecursor selectcursor scrollbar panel faceframe screenframe"
            .split(" ");
    var images = Object.create(null), groups = Object.create(null);
    function image(group, id) {
        var key = group + "/" + id, entry = groups[key];
        if (!entry)
            return null;
        if (!images[key]) {
            var folder = group < 16 ? "graphics/" + gfx[group] : "ui/" + ui[group - 18];
            var ext = [ ".png", ".jpg", ".bmp" ][entry[2]];
            if (!ext)
                throw Error("Unknown image format " + entry[2]);
            var pic = db.picture(folder, entry[3] + ext);
            pic.getId = constant(entry[1]);
            pic.getName = constant(entry[3]);
            images[key] = pic;
        }
        return images[key];
    }
    db.resources.forEach(function(r) { groups[r[0] + "/" + r[1]] = r; });
    function resources(group, runtime) {
        var items = runtime ? [] : db.resources.filter(function(r) { return r[0] === group; });
        return {
            getCount : constant(items.length),
            getData : function(i) { return items[i] ? image(group, items[i][1]) : null; },
            getCollectionDataFromId : function(id, color) { return this.getDataFromId(id); },
            getDataFromId : function(id) { return runtime ? null : image(group, id); }
        };
    }
    base.getGraphicsResourceList = function(type, runtime) { return resources(type, runtime); };
    base.getUIResourceList = function(type, runtime) { return resources(type + 18, runtime); };
    function resource(value) {
        return root.createResourceHandle((value >>> 16) === 1, (value >>> 16) > 1 ? -1 : value & 65535,
                                         0, 0, 0);
    }
    root.createResourceHandle = function(runtime, id, palette, x, y) {
        return {
            isEqualHandle : function(h) {
                return !!h && h.getResourceId() === id && h.getHandleType() === (runtime ? 1 : 0);
            },
            getHandleType : constant(runtime ? 1 : 0),
            getResourceId : constant(id),
            getColorIndex : constant(palette),
            getSrcX : constant(x),
            getSrcY : constant(y),
            isNullHandle : constant(id < 0)
        };
    };
    var tiles;
    function cell(x, y, upper) {
        if (!Number.isInteger(x) || !Number.isInteger(y) || x < 0 || x >= current.getMapWidth() ||
            y < 0 || y >= current.getMapHeight())
            return -1;
        return (upper ? current.getMapHeight() : 0) * current.getMapWidth() +
               y * current.getMapWidth() + x;
    }
    session.getMapChipGraphicsHandle = function(x, y, upper) {
        var i = cell(x, y, upper), v = tiles[i];
        if (i < 0 || !(v & 0x2fffffff))
            return root.createResourceHandle(false, -1, 0, 0, 0);
        return root.createResourceHandle(!(v & 0x20000000), (v >>> 16) & 4095, 0, v & 255,
                                         (v >>> 8) & 255);
    };
    session.setMapChipGraphicsHandle = function(x, y, upper, handle) {
        var i = cell(x, y, upper);
        if (i < 0)
            return;
        var id = handle.getResourceId(), sx = handle.getSrcX(), sy = handle.getSrcY();
        if (id > 4095 || sx < 0 || sx > 255 || sy < 0 || sy > 255)
            throw RangeError("Map chip");
        tiles[i] = id < 0 ? 0
                          : (handle.getHandleType() ? 0 : 0x20000000) | (upper ? 0x10000000 : 0) |
                                (id << 16) | (sy << 8) | sx;
    };
    function drawTiles(map, data, x, y) {
        var w = map.getMapWidth(), h = map.getMapHeight(), sw = root.getMapChipWidth(),
            sh = root.getMapChipHeight();
        var maxX = Math.min(w, Math.ceil((root.getGameAreaWidth() - x) / sw));
        var maxY = Math.min(h, Math.ceil((root.getGameAreaHeight() - y) / sh));
        for (var offset = 0; offset < 2 * w * h; offset += w * h) {
            for (var j = Math.max(0, Math.floor(-y / sh)); j < maxY; j++) {
                for (var i = Math.max(0, Math.floor(-x / sw)); i < maxX; i++) {
                    var v = data[offset + j * w + i];
                    if (!(v & 0x20000000))
                        continue;
                    var id = (v >>> 16) & 4095, pic = image(0, id);
                    if (!pic)
                        throw Error("Missing map chip " + id);
                    pic.drawParts(x + i * sw, y + j * sh, (v & 255) * sw, ((v >>> 8) & 255) * sh, sw,
                                  sh);
                }
            }
        }
    }
    session.drawMapSet = function(x, y) {
        if (session.isMapState(0))
            drawTiles(current, tiles, x - session.getScrollPixelX(), y - session.getScrollPixelY());
    };
    session.drawMapGrid = function(color, alpha) {
        var g = root.getGraphicsManager(), w = root.getGameAreaWidth(), h = root.getGameAreaHeight();
        for (var x = -session.getScrollPixelX() % 32; x < w; x += 32)
            g.fillRange(x, 0, 1, h, color, alpha);
        for (var y = -session.getScrollPixelY() % 32; y < h; y += 32)
            g.fillRange(0, y, w, 1, color, alpha);
    };
    session.drawUnitSet = function(player, enemy, ally, index, index2) {
        if (!session.isMapState(1))
            return;
        function draw(unit) {
            if (!unit.isInvisible() && unit.getAliveState() === 0)
                global.UnitRenderer.drawScrollUnit(unit, unit.getMapX() * 32, unit.getMapY() * 32, {
                    animationIndex : index,
                    direction : unit.getDirection(),
                    handle : null,
                    isScroll : true,
                    colorIndex : -1,
                    alpha : 255,
                    degree : 0,
                    isReverse : false
                });
        }
        if (player)
            players.forEach(draw);
        if (enemy)
            teams[0].forEach(draw);
        if (ally)
            teams[1].forEach(draw);
    };
    var pictures = Object.create(null), backgrounds = Object.create(null), sounds = Object.create(null),
        strings = Object.create(null);
    db.labels.forEach(function(r) { strings[r[0]] = r[1]; });
    root.queryCommand = function(key) {
        if (!(key in strings))
            throw Error("Unknown command " + key);
        return strings[key];
    };
    db.aliases.forEach(function(r) { [sounds, backgrounds, pictures][r[0]][r[1]] = r; });
    function resolvePicture(record, offset) {
        return record && record[2] < 65536 ? image(record[3] + offset, record[2]) : null;
    }
    root.queryUI = function(key) {
        if (active && key === "mapcursor")
            db.focus(session.getMapCursorX() * 32 + 16 - session.getScrollPixelX(),
                     session.getMapCursorY() * 32 + 16 - session.getScrollPixelY());
        return resolvePicture(pictures[key], 18);
    };
    root.queryGraphics = function(key) { return resolvePicture(backgrounds[key], 0); };
    var media = {}, playing = null, previous = [], channels = Object.create(null);
    property(media, "SoundVolume", 100);
    property(media, "MusicVolume", 100);
    media.clearMusicCache = function() { previous = []; };
    media.musicPlay = function(handle, mode) {
        if (mode === 0 && playing)
            previous.push(playing);
        playing = handle;
    };
    media.musicStop = function(
        mode) { playing = mode === 0 && previous.length ? previous.pop() : null; };
    media.resetMusicList = function() {
        playing = null;
        previous = [];
    };
    media.getCurrentMusicHandle = function() { return playing; };
    media.soundPlay = function(handle, id) { channels[id] = handle; };
    media.soundStop = function(id) { delete channels[id]; };
    root.getMediaManager = constant(media);
    root.querySoundHandle = function(key) { return sounds[key] ? resource(sounds[key][2]) : null; };
    root.getAppScreenMode = constant(0);
    var scene = 0, next = -1;
    root.getBaseScene = root.getCurrentScene = function() { return scene; };
    root.changeScene = function(id) {
        if (!Number.isInteger(id) || id < 0 || id > 6)
            throw Error("Unknown scene");
        next = id;
    };
    var globals = switchTable(db.globals);
    meta.getGlobalSwitchTable = constant(globals);
    function conditions(items) {
        for (var i = 0; i < items.length; i += 3) {
            var group = items[i], key = items[i + 1], mode = items[i + 2];
            if (group > 1 || mode > 1)
                throw Error("Unsupported switch condition");
            var table = group ? session.getLocalSwitchTable() : globals;
            var index = table.getSwitchIndexFromId(key);
            if (index < 0 || table.isSwitchOn(index) !== (mode === 0))
                return false;
        }
        return true;
    }
    base.getDifficultyList = constant(list(db.difficulties.map(function(r) {
        return {
            getId : constant(r[0]),
            getName : constant(r[1]),
            getDescription : constant(r[2]),
            getMapId : constant(r[3]),
            isGlobalSwitchOn : function() { return conditions(r[4]); }
        };
    })));
    var chain = [], eventResult = 0;
    property(session, "ActiveEventUnit", null);
    root.isEventSceneActived = function() { return chain.length !== 0; };
    root.getChainEventCount = function() { return chain.length; };
    root.getChainEvent = function(i) { return chain[i].event; };
    root.getEventExitCode = function() { return eventResult; };
    var messages = [];
    root.resetConsole = function() { messages.length = 0; };
    root.log = function(text) {
        if (messages.length === 32)
            messages.shift();
        messages.push(String(text).slice(0, 256));
    };
    function skillReferences() { return {getTypeCount : constant(0), getHiddenCount : constant(0)}; }
    var jobs = list(db.jobs.map(function(j) {
        return {
            getId : constant(j[0]),
            getSkillReferenceList : skillReferences,
            getName : constant(j[1]),
            getDescription : constant(j[2]),
            getParameterBonus : constant({getAssistValue : function(k) { return j[3 + k] | 0; }}),
            getGrowthBonus : constant({getAssistValue : function(k) { return j[14 + k] | 0; }}),
            getMaxParameter : function(k) { return j[25 + k] | 0; }
        };
    }));
    base.getClassList = constant(jobs);
    base.getPlayerList = constant(list(db.players.map(unit)));
    function appear(cmd) {
        var id = cmd[5], u = meta.getTotalPlayerList().getDataFromId(id);
        if (!u) {
            for (var i = 0; i < db.players.length; i++)
                if (db.players[i][0] === id) {
                    u = unit(db.players[i]);
                    players.push(u);
                    break;
                }
        }
        if (!u)
            throw Error("Unknown player " + id);
        u.setMapX(cmd[3]);
        u.setMapY(cmd[4]);
        u.setDirection(cmd[6]);
        u.setSortieState(0);
        u.setAliveState(0);
        u.setInvisible(false);
    }
    var commandData = null;
    root.getEventCommandObject = function() { return commandData; };
    root.getEventCommandType = function() { return commandData ? commandData.type : -1; };
    root.setEventExitCode = function(code) { eventResult = code; };
    root.endEventCommand = function(code) {
        eventResult = code;
        commandData = null;
    };
    function openCommand(cmd) {
        if (commandData)
            throw Error("Nested modal event");
        commandData = {
            type : cmd[0],
            getMessage : constant(cmd[1]),
            getInfoType : constant(cmd[3]),
            getX : constant(cmd[4]),
            getY : constant(cmd[5]),
            isCenterShow : constant(!!cmd[6]),
            isGraphicsSkip : constant(false),
            isBackTarget : constant(false),
            getEventCommandName : constant(cmd[1]),
            custom : cmd[2] ? Function("return (" + cmd[2] + "\n)")() : {}
        };
        var entered = global.ScriptCall_Enter(global.SceneType.EVENT, cmd[0]);
        if (!entered)
            commandData = null;
    }
    function execute() {
        if (commandData)
            return;
        while (chain.length) {
            var step = chain[chain.length - 1], commands = step.event.getCommands();
            if (step.wait > 0 && !root.isEventSkipMode()) {
                step.wait--;
                return;
            }
            if (step.at >= commands.length) {
                chain.pop();
                continue;
            }
            var cmd = commands[step.at++];
            if (typeof cmd === "function") {
                cmd();
                continue;
            }
            switch (cmd[0]) {
            case 1000:
                appear(cmd);
                break;
            case 500:
                root.changeScene(cmd[3]);
                break;
            case 102:
                openCommand(cmd);
                return;
            case 501:
                if (cmd[3] !== 0) {
                    openCommand(cmd);
                    return;
                }
                Function(cmd[2])();
                break;
            case 502:
                step.wait = cmd[3];
                break;
            case 503:
                for (var i = 3; i < cmd.length; i += 3) {
                    if (cmd[i] > 1 || cmd[i + 2] > 1)
                        throw Error("Unsupported switch operation");
                    var table = cmd[i] ? session.getLocalSwitchTable() : globals;
                    table.setSwitch(table.getSwitchIndexFromId(cmd[i + 1]), cmd[i + 2] === 0);
                }
                break;
            default:
                throw Error("Unsupported event command " + cmd[0]);
            }
        }
        eventResult = 0;
    }
    function mapEvent(r) {
        var e = {
            getId : constant(r[0]),
            getEventType : constant(r[1]),
            getName : constant(r[3]),
            getAssociateRecollectionEvent : constant(null),
            isEvent : function() {
                if (r[5])
                    throw Error("Unsupported turn comparison");
                return !!r[2] && (!r[4] || r[4] === session.getTurnCount()) && conditions(r[6]);
            },
            getCommands : constant(r[7])
        };
        e.getUnitEventInfo = constant({getUnitEventType : constant(r[8])});
        e.startEvent = function() {
            chain.push({event : e, at : 0, wait : 0});
            eventResult = 2;
            execute();
        };
        property(e, "ExecutedMark", 0);
        return e;
    }

    // Only project-local read operations are exposed. Never instantiate COM.
    global.ActiveXObject = function(type) {
        if (type !== "Scripting.FileSystemObject")
            throw Error("Unavailable external service " + type);
        function local(name) {
            var path = String(name).replace(/\\/g, "/").replace(/^\.\//, "");
            if (!path || path.charAt(0) === "/" || /[:\0]/.test(path) || /(^|\/)\.\.?($|\/)/.test(path))
                throw Error("Invalid relative path");
            return path;
        }
        this.GetFolder = function(name) {
            var key = local(name);
            if (key.toLowerCase() !== "save" || !db.hasSaveFolder())
                throw Error("No such game folder");
            return {Name : key, Path : key};
        };
        this.OpenTextFile = function(name, mode) {
            if (mode !== 1)
                throw Error("Unsupported file mode");
            var value = db.readText(local(name)), closed = false;
            function close() { closed = true; }
            return {
                ReadAll : function() {
                    if (closed)
                        throw Error("Closed");
                    var text = value;
                    value = "";
                    return text;
                },
                Close : close,
                close : close
            };
        };
    };
    var pointShop = {items : [], stock : []};
    pointShop.getShopItemArray = function() { return this.items.slice(); };
    pointShop.getInventoryNumberArray = function() { return this.stock.slice(); };
    base.getPointShop = constant(pointShop);
    function switchTable(rows) {
        function at(i) {
            if (!rows[i])
                throw RangeError("Switch index");
            return rows[i];
        }
        return {
            getSwitchCount : constant(rows.length),
            getSwitchIndexFromId : function(id) {
                for (var i = 0; i < rows.length; i++)
                    if (rows[i][0] === id)
                        return i;
                return -1;
            },
            getSwitchName : function(i) { return at(i)[1]; },
            getSwitchDescription : function(i) { return at(i)[2]; },
            isSwitchOn : function(i) { return at(i)[3] === 1; },
            setSwitch : function(i, value) { at(i)[3] = value ? 1 : 0; }
        };
    }
    function unit(r) {
        var u = {
            getId : constant(r[0]),
            getName : constant(r[1]),
            getDescription : constant(r[2]),
            getUnitType : constant(r[6]),
            getImportance : constant(r[7]),
            custom : r[8] ? Function("return (" + r[8] + "\n)")() : {}
        };
        property(u, "MapX", r[3]);
        property(u, "MapY", r[4]);
        property(u, "Lv", r[5]);
        property(u, "MovePanelVisible", true);
        u.isMovePanelVisible = u.getMovePanelVisible;
        property(u, "OrderMark", 0);
        property(u, "ReactionTurnCount", 0);
        property(u, "MostResentMov", 0);
        property(u, "Direction", 4);
        property(u, "CustomCharChipHandle", null);
        property(u, "Mhp", r[19]);
        u.saveMhp = u.setMhp;
        u.getFaceResourceHandle = function() { return resource(r[52]); };
        u.getCharChipResourceHandle = function() { return resource(r[51]); };
        u.getSkillReferenceList = skillReferences;
        u.getClass = function() { return jobs.getDataFromId(r[50]); };
        var events = r[53].map(mapEvent), pattern = null;
        u.getUnitEventCount = constant(events.length);
        u.getUnitEvent = function(i) { return events[i] || null; };
        u.createAIPattern = function() {
            var p = r[54];
            if (!p.length)
                return null;
            pattern = {
                getPatternType : constant(p[0]),
                getDisableFlag : constant(p[2]),
                getApproachPatternInfo : constant({isRangeOnly : constant(!!p[1])}),
                getWaitPatternInfo : constant({isWaitOnly : constant(!!p[1])})
            };
            return pattern;
        };
        u.getAIPattern = function() { return pattern; };
        u.getTurnStateList = constant(list([]));
        u.setParamValue = function(n, v) {
            if (n < 0 || n >= 11)
                throw RangeError("Parameter");
            r[19 + n] = v;
        };
        ["Hp", "Exp", "Wait", "Invisible", "Immortal", "Injury", "ActionStop", "SortieState",
         "AliveState", "ClassUpCount"]
            .forEach(function(key, i) {
                var flag = i >= 2 && i <= 6;
                property(u, key, flag ? !!r[i + 9] : r[i + 9]);
                if (flag)
                    u["is" + key] = u["get" + key];
            });
        u.getParamValue = function(n) {
            if (n < 0 || n >= 11)
                throw RangeError("Parameter");
            return r[19 + n];
        };
        var style = {};
        ["FusionParent", "FusionChild", "FusionData", "MetamorphozeData", "FusionAttackData"].forEach(
            function(k) { property(style, k, null); });
        style.clearFusionInfo = function() {
            style.setFusionParent(null);
            style.setFusionChild(null);
            style.setFusionData(null);
        };
        u.getUnitStyle = constant(style);
        u.getItem = function(i) {
            if (!Number.isInteger(i) || i < 0 || i >= 20)
                throw RangeError("Item slot");
            if (r[30 + i] !== 4294967295)
                throw Error("Unsupported equipment " + r[30 + i]);
            return null;
        };
        return u;
    }
    var players = [], teams = null;
    function loadSession(map) {
        var row = db.maps[allMapsIndex(map)];
        tiles = new Uint32Array(row[14]);
        if (!row[11])
            throw Error("Unsupported map roster " + map.getId());
        if (!row[13])
            throw Error("Unsupported event data on map " + map.getId());
        ["Place", "Auto", "Talk", "Opening", "Ending", "Communication"].forEach(function(
            key, i) { session["get" + key + "EventList"] = constant(list(row[13][i].map(mapEvent))); });
        session.getMapCommonEventList = constant(list([]));
        session.setTurnCount(1);
        teams = row[11].map(function(group) { return group.map(unit); });
        map.getLocalSwitchTable = session.getLocalSwitchTable =
            constant(switchTable(row[12].map(function(r) { return r.slice(); })));
    }
    function allMapsIndex(map) {
        for (var i = 0; i < db.maps.length; i++)
            if (db.maps[i][0] === map.getId())
                return i;
        throw Error("Unknown map");
    }
    meta.getTotalPlayerList = constant(list(players));
    ["Enemy", "Ally", "Guest"].forEach(function(
        key, n) { session["get" + key + "List"] = function() { return list(teams[n]); }; });
    session.getUnitFromPos = function(x, y) {
        var lists = [ players, teams[0], teams[1], teams[2] ];
        for (var n = 0; n < lists.length; n++)
            for (var j = 0; j < lists[n].length; j++) {
                var u = lists[n][j];
                if (u.getMapX() === x && u.getMapY() === y && u.getAliveState() === 0 &&
                    !u.isInvisible())
                    return u;
            }
        return null;
    };
    session.joinGuestUnit = function() {
        while (teams[2].length)
            players.push(teams[2].shift());
    };
    root.getGraphicsManager().drawCharText = function(
        x, y, text, count, color, alpha,
        font) { this.drawText(x, y, count < 0 ? text : text.slice(0, count), -1, color, alpha, font); };
    root.drawWavePanel = function(indices, pic, offset) {
        if (!pic || !indices)
            return;
        var w = current.getMapWidth(), height = pic.getHeight();
        indices.forEach(function(i) {
            pic.drawParts(i % w * 32 - session.getScrollPixelX(),
                          Math.floor(i / w) * 32 - session.getScrollPixelY(), 0,
                          offset % Math.max(1, height - 31), 32, 32);
        });
    };
    root.drawFadeLight = function(indices, color, alpha) {
        if (!indices)
            return;
        var w = current.getMapWidth(), g = root.getGraphicsManager();
        indices.forEach(function(i) {
            g.fillRange(i % w * 32 - session.getScrollPixelX(),
                        Math.floor(i / w) * 32 - session.getScrollPixelY(), 32, 32, color, alpha);
        });
    };
    var terrain = Object.create(null), animations = Object.create(null);
    root.queryAnime = function(key) { return animations[key] || null; };
    db.terrain.forEach(function(t) {
        var records = Object.create(null);
        t[4].forEach(function(r) {
            records[r[0]] = {
                getId : constant(r[0]),
                getName : constant(r[1]),
                getDescription : constant(r[2]),
                getDef : constant(r[4] | 0),
                getMdf : constant(r[5] | 0),
                getAvoid : constant(r[6] | 0),
                getAutoRecoveryValue : constant(r[7] | 0),
                getSkillReferenceList : skillReferences,
                custom : r[3] ? Function("return (" + r[3] + "\n)")() : {}
            };
        });
        terrain[t[0]] = function(x, y) { return records[t[3][y * t[1] + x]] || null; };
    });
    session.getTerrainFromPos = function(x, y, upper) {
        var n = cell(x, y, upper);
        if (n < 0)
            return null;
        var v = tiles[n], lookup = terrain[(v >>> 16) & 4095];
        if (!lookup || !(v & 0x20000000))
            return null;
        return lookup(v & 255, (v >>> 8) & 255);
    };
    var relative = 0;
    session.increaseRelativeTurn = function() { relative++; };
    session.getRelativeTurnCount = function() { return relative; };
    media.getActiveMusicHandle = media.getCurrentMusicHandle;
    root.getEventGenerator = function() {
        var actions = [];
        return {
            locationFocus : function(x, y) {
                actions.push(function() {
                    session.setMapCursorX(x);
                    session.setMapCursorY(y);
                });
            },
            sceneChange : function(id) { actions.push([ 500, "", "", id ]); },
            wait : function(t) { actions.push([ 502, "", "", t ]); },
            infoWindow : function(text, type, x, y,
                                  center) { actions.push([ 102, text, "", type, x, y, center ]); },
            hpRecovery : function(unit, anime, value) {
                actions.push(function() { unit.setHp(Math.min(unit.getMhp(), unit.getHp() + value)); });
            },
            damageHit : function(
                unit, anime,
                value) { actions.push(function() { unit.setHp(Math.max(0, unit.getHp() - value)); }); },
            execute : function() {
                var e = mapEvent([ -1, 8, 1, "", 0, 0, [], actions ]);
                actions = [];
                e.startEvent();
                return e;
            }
        };
    };
    var fonts = [];
    db.styles.forEach(function(row) {
        if (row[1] < 256)
            fonts[row[1]] = textStyles[row[0]].getFont();
    });
    base.getFontList = constant(list(fonts));
    root.isTestPlay = constant(false);
    root.endGame = function() { finished = true; };

    var effect = {};
    property(effect, "Color", 0);
    property(effect, "Alpha", 0);
    property(effect, "Range", 4);
    effect.resetEffect = function() {
        effect.setColor(0);
        effect.setAlpha(0);
        effect.setRange(4);
    };
    root.getScreenEffect = constant(effect);
    var controller = {
        newGame : function() {
            var difficulty = meta.getDifficulty();
            current = allMaps.getDataFromId(difficulty ? difficulty.getMapId() : db.start);
            if (!current)
                throw Error("Missing start map " + db.start);
            loadSession(current);
            players.length = 0;
            root.changeScene(3);
        },
        getSceneBackgroundImage : function(type) {
            var key = [ "titleback", "gameoverback", "endingback" ][type];
            return key ? root.queryGraphics(key) : null;
        },
        initializeMetaSession : function(difficulty) { meta.setDifficulty(difficulty); }
    };
    controller.isActivatedFromSaveFile = constant(false);
    root.getSceneController = constant(controller);
    meta.isFirstSetup = function() { return scene === 3 && !controller.isActivatedFromSaveFile(); };
    root.isOpeningEventSkip = function() { return root.isEventSkipMode(); };
    var states = [ true, true, true, true, true, true, true, true, true ];
    session.isMapState = function(id) { return states[id] === true; };
    session.setMapState = function(id, on) { states[id] = !!on; };
    property(session, "StartEndType", 0);
    root.isSystemSettings = function(id) { return id >= 0 && id <= 5; };
    return function(stage) {
        if (stage === -2)
            return commandData ? commandData.type : -1;
        if (stage >= 0) {
            if (stage === 1 && commandData)
                global.ScriptCall_Draw(global.SceneType.EVENT, 2, commandData.type);
            if (effect.getAlpha() > 0 &&
                ((effect.getRange() === 2 && stage === 1) || (effect.getRange() <= 1 && stage === 0)))
                root.getGraphicsManager().fillRange(0, 0, root.getGameAreaWidth(),
                                                    root.getGameAreaHeight(), effect.getColor(),
                                                    effect.getAlpha());

            return -1;
        }
        if (!setup)
            frame++;
        if (chain.length)
            execute();
        setup = false;
        if (finished)
            return -2;
        if (next === -1)
            return -1;
        scene = next;
        next = -1;
        active = scene >= 3 && scene <= 5 ? session : null;
        return scene;
    };
})
)api"
