R"gml(
local project=resource("")
assert(project.resourceType=="GMProject","invalid project")
local settings=resource("options/main/options_main.yy",true)
local fps=(settings and settings.option_game_speed) or 60
local room=resource(project.RoomOrderNodes[1].roomId.path)
local width,height=room.roomSettings.Width,room.roomSettings.Height
viewport(width,height,fps)

local types,sprites,fonts={},{},{}
local held,pressed,released={},{},{}
globals={room_width=width,room_height=height,room_speed=fps,current_time=0,delta_time=1e6/fps,
    c_white=0xffffff,c_black=0,c_red=255,c_green=65280,c_blue=16711680,
    fa_left=0,fa_center=1,fa_right=2,fa_top=0,fa_middle=1,fa_bottom=2,
    vk_anykey=1,vk_left=37,vk_up=38,vk_right=39,vk_down=40,vk_enter=13,vk_escape=27,
    vk_space=32,pi=math.pi,["true"]=true,["false"]=false}
globalvars={}
local instances,drawOrder={},{}
local restart,ended=false,false
local bg=0xff000000
local color,font,halign,valign=0xffffff,16,0,0
local function str(v)
    if type(v)=="number" then return math.tointeger(v) and string.format("%d",v) or string.format("%.2f",v) end
    return tostring(v)
end
function api.keyboard_check(i) return (i==1 and next(held)~=nil) or held[i]==true end
function api.keyboard_check_pressed(i) return (i==1 and next(pressed)~=nil) or pressed[i]==true end
function api.keyboard_check_released(i) return (i==1 and next(released)~=nil) or released[i]==true end
function api.ord(s) return s:byte() end
function api.clamp(v,a,b) return math.min(b,math.max(a,v)) end
function api.motion_set(dir,speed) current.direction,current.speed=dir,speed end
function api.lengthdir_x(len,dir) return len*math.cos(math.rad(dir)) end
function api.lengthdir_y(len,dir) return -len*math.sin(math.rad(dir)) end
function api.randomize() math.randomseed() end
function api.choose(...) return (select(math.random(select("#",...)),...)) end
function api.random(n) return math.random()*n end
function api.irandom(n) return math.random(0,n) end
function api.random_range(a,b) return a+math.random()*(b-a) end
function api.irandom_range(a,b) return math.random(a,b) end
function api.room_restart() restart=true end
function api.game_end() ended=true end
function api.draw_set_font(id) font=fonts[id] or 16 end
function api.draw_set_color(c) color=c end
api.draw_set_colour=api.draw_set_color
function api.draw_set_halign(v) halign=v end
function api.draw_set_valign(v) valign=v end
function api.draw_text(x,y,text)
    caption(str(text),x,y-font*valign*.5,font,color,halign)
end
api.string=str
for _,k in ipairs({"abs","sin","cos","sqrt","floor","ceil","min","max"}) do api[k]=math[k] end
local function draw(o)
    local s=o.sprite
    if not s then return end
    local frame=s.frames[math.floor(o.image_index)%#s.frames+1]
    local x=(s.width*.5-s.ox)*o.image_xscale
    local y=(s.height*.5-s.oy)*o.image_yscale
    local a=-math.rad(o.image_angle)
    local c,r=math.cos(a),math.sin(a)
    paint(frame,o.x+x*c-y*r,o.y+x*r+y*c,o.image_xscale,o.image_yscale,a,
        (o.image_blend&0xffffff)|(math.floor(api.clamp(o.image_alpha,0,1)*255)<<24))
end
function api.draw_self() draw(current) end
local function folder(path) return assert(path:match("^(.*/)")) end
local function properties(list)
    local map={}
    for _,p in ipairs(list or {}) do
        local v=p.value
        if p.varType==3 then v=v:lower()=="true" or v=="1"
        elseif p.varType~=2 then v=assert(tonumber(v),"unsupported property "..p.name) end
        map[p.name]=v
    end
    return map
end
local events={[0]="Create",[3]="Step",[4]="Collision",[8]="Draw"}
local eventCount=0
for _,res in ipairs(project.resources) do
    local name,path=res.id.name,res.id.path
    if path:match("^objects/") then
        local obj=resource(path)
        assert(not obj.physicsObject and not obj.parentObjectId,"requires standalone objects")
        local def={props=properties(obj.properties),events={},visible=obj.visible,sprite=obj.spriteId and obj.spriteId.name}
        types[name]=def
        for _,e in ipairs(obj.eventList) do
            assert(not e.isDnD and events[e.eventType],"unsupported object event")
            local key=events[e.eventType].."_"..(e.collisionObjectId and e.collisionObjectId.name or str(e.eventNum))
            assert(e.eventType~=8 or e.eventNum==0 or e.eventNum==64,"unsupported draw event")
            local script=folder(path)..key..".gml"
            def.events[key]=compile(source(script),script)
            eventCount=eventCount+1
        end
    elseif path:match("^sprites/") then
        local s=resource(path)
        local seq=s.sequence
        local def={frames={},width=s.width,height=s.height,ox=seq.xorigin,oy=seq.yorigin,
            rate=seq.playbackSpeed/(seq.playbackSpeedType==0 and fps or 1),
            l=s.bbox_left,r=s.bbox_right+1,t=s.bbox_top,b=s.bbox_bottom+1}
        for _,f in ipairs(s.frames) do table.insert(def.frames,texture(folder(path)..f.name..".png")) end
        assert(#def.frames>0,"missing sprite frames")
        sprites[name]=def
    elseif path:match("^fonts/") then
        fonts[name]=resource(path).size*4/3
        globals[name]=name
    end
end
assert(eventCount>0,"missing GML events")
local function run(o,event,collision)
    local fn=o.events[event]
    if fn then
        other,current,locals=collision,o,{}
        fn()
        return true
    end
end
local function dimensions(o)
    local s=o.sprite
    if s then
        o.sprite_width=s.width*math.abs(o.image_xscale)
        o.sprite_height=s.height*math.abs(o.image_yscale)
        local l,r=(s.l-s.ox)*o.image_xscale,(s.r-s.ox)*o.image_xscale
        local t,b=(s.t-s.oy)*o.image_yscale,(s.b-s.oy)*o.image_yscale
        o.bbox_left,o.bbox_right=o.x+math.min(l,r),o.x+math.max(l,r)
        o.bbox_top,o.bbox_bottom=o.y+math.min(t,b),o.y+math.max(t,b)
    end
end
local function enter()
    instances,drawOrder,first,restart={},{},{},false
    local ids={}
    assert(not room.creationCodeFile or room.creationCodeFile=="","room code unsupported")
    for _,layer in ipairs(room.layers) do
        if layer.resourceType=="GMRBackgroundLayer" then
            assert(not layer.spriteId,"background sprite unsupported")
            if layer.visible then bg=layer.colour end
        else
            assert(layer.resourceType=="GMRInstanceLayer","unsupported layer")
            for _,v in ipairs(layer.instances) do
                assert(not v.hasCreationCode and #(v.properties or {})==0,"unsupported instance overrides")
                local name=v.objectId.name
                local def=assert(types[name],"missing object "..name)
                local o={kind=name,events=def.events,x=v.x,y=v.y,xstart=v.x,ystart=v.y,
                    xprevious=v.x,yprevious=v.y,speed=0,direction=0,image_angle=v.rotation,
                    image_index=v.imageIndex,image_speed=v.imageSpeed,image_alpha=v.colour>>24,
                    image_blend=v.colour&0xffffff,image_xscale=v.scaleX,image_yscale=v.scaleY,
                    visible=layer.visible and def.visible,depth=layer.depth,order=#drawOrder+1,
                    sprite_width=0,sprite_height=0}
                o.image_alpha=o.image_alpha/255
                if def.sprite then o.sprite=assert(sprites[def.sprite],"missing sprite") end
                dimensions(o)
                for k,val in pairs(def.props) do o[k]=val end
                ids[v.name]=o
                drawOrder[#drawOrder+1]=o
            end
        end
    end
    for _,id in ipairs(room.instanceCreationOrder) do
        local o=assert(ids[id.name],"missing room instance")
        instances[#instances+1]=o
        first[o.kind]=first[o.kind] or o
        run(o,"Create_0")
    end
    assert(#instances>0 and #instances==#drawOrder,"invalid creation order")
    table.sort(drawOrder,function(a,b)
        if a.depth==b.depth then return a.order<b.order end
        return a.depth>b.depth
    end)
end
function release_keys() held,pressed,released={},{},{} end
function input_event(key,down)
    if down then
        if not held[key] then pressed[key]=true end
        held[key]=true
    else
        if not held[key] then pressed[key]=true end
        held[key]=nil
        released[key]=true
    end
end
function step()
    if ended then return end
    globals.current_time=globals.current_time+1000/fps
    for _,o in ipairs(instances) do o.xprevious,o.yprevious=o.x,o.y run(o,"Step_1") end
    for _,o in ipairs(instances) do run(o,"Step_0") end
    pressed,released={},{}
    for _,o in ipairs(instances) do
        o.x=o.x+api.lengthdir_x(o.speed,o.direction)
        o.y=o.y+api.lengthdir_y(o.speed,o.direction)
        if o.sprite then o.image_index=(o.image_index+o.image_speed*o.sprite.rate)%#o.sprite.frames end
        dimensions(o)
    end
    for i,a in ipairs(instances) do
        if a.sprite then
            for j=i+1,#instances do
                local b=instances[j]
                if b.sprite and a.bbox_left<b.bbox_right and a.bbox_right>b.bbox_left
                    and a.bbox_top<b.bbox_bottom and a.bbox_bottom>b.bbox_top then
                    run(a,"Collision_"..b.kind,b)
                    run(b,"Collision_"..a.kind,a)
                end
            end
        end
    end
    for _,o in ipairs(instances) do run(o,"Step_2") end
    if restart then enter() end
end
function render()
    background(bg,ended)
    for _,o in ipairs(drawOrder) do
        if o.visible and not run(o,"Draw_0") then draw(o) end
    end
    for _,o in ipairs(drawOrder) do if o.visible then run(o,"Draw_64") end end
end
enter()
render()
)gml"
