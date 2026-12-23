R"cc(
local cc,ccui={},{}
local director,files,app,scheduler,prefs={},{},{},{},{}
local win={width=960,height=640}
local search={"","src/"}
local scene,ended=nil,false
local jobs,lastId={},0
local function singleton(t) function t:getInstance() return t end return t end
cc.Director=singleton(director)
cc.FileUtils=singleton(files)
cc.UserDefault=singleton(prefs)
cc.Application=singleton(app)
cc.PLATFORM_OS_ANDROID,cc.PLATFORM_OS_WINDOWS=3,0
function app:getTargetPlatform() return platform end
function director:getWinSize() return {width=win.width,height=win.height} end
function director:getOpenGLView() return director end
function director:setDesignResolutionSize(w,h,policy)
    viewport(w,h)
    win.width,win.height=w,h
end
function director:getRunningScene() return scene end
function director:runWithScene(s) scene=assert(s) end
director.replaceScene=director.runWithScene
function director:endToLua() ended=true end
function director:getScheduler() return scheduler end
function scheduler:scheduleScriptFunc(fn,interval,paused)
    lastId=lastId+1
    jobs[lastId]={fn=fn,period=math.max(0,interval),time=0,paused=paused}
    return lastId
end
function scheduler:unscheduleScriptEntry(id) jobs[id]=nil end
function prefs:getIntegerForKey(key,default) return get_integer(key,default or 0) end
function prefs:setIntegerForKey(key,value) set_integer(key,value) end
function files:addSearchResolutionsOrder(s)
    assert(s:match("^[%w_/%-]+$") and #search<64)
    search[#search+1]=s.."/"
end
files.addSearchPath=files.addSearchResolutionsOrder
local function find(path)
    for _,prefix in ipairs(search) do if exists(prefix..path) then return prefix..path end end
    error("missing Cocos2d-x asset "..path)
end

local node={}
node.__index=node
local function new(kind)
    local centered=kind=="sprite" or kind=="text" or kind=="button"
    local full=kind=="layer" or kind=="scene"
    return setmetatable({kind=kind,px=0,py=0,sx=1,sy=1,angle=0,visible=true,
        ax=centered and .5 or 0,ay=centered and .5 or 0,w=full and win.width or 0,
        h=full and win.height or 0,children={},actions={},listeners={}},node)
end
local function point(x,y) if type(x)=="table" then return x.x,x.y end return x,y end
function cc.p(x,y) return {x=x,y=y} end
function cc.c4b(r,g,b,a) return r|(g<<8)|(b<<16)|(a<<24) end
function cc.rectContainsPoint(r,p)
    return p.x>=r.x and p.x<=r.x+r.width and p.y>=r.y and p.y<=r.y+r.height
end
function node:setPosition(x,y) self.px,self.py=point(x,y) end
function node:setPositionX(x) self.px=x end
function node:setPositionY(y) self.py=y end
function node:getPosition() return self.px,self.py end
function node:getPositionX() return self.px end
function node:getPositionY() return self.py end
function node:setAnchorPoint(x,y) self.ax,self.ay=point(x,y) end
function node:setScale(x,y) self.sx,self.sy=x,y or x end
function node:setRotation(a) self.angle=a end
function node:setVisible(v) self.visible=v end
function node:setContentSize(w,h)
    if type(w)=="table" then w,h=w.width,w.height end
    self.w,self.h=w,h
end
function node:getContentSize() return {width=self.w,height=self.h} end
function node:getBoundingBox()
    return {x=self.px-self.ax*self.w*self.sx,y=self.py-self.ay*self.h*self.sy,
            width=self.w*self.sx,height=self.h*self.sy}
end
local serial=0
function node:addChild(child,z,tag)
    assert(not child.parent,"node already attached")
    local ancestor=self
    while ancestor do assert(ancestor~=child,"cyclic node") ancestor=ancestor.parent end
    serial=serial+1
    child.z,child.serial,child.tag,child.parent=z or 0,serial,tag,self
    local list=self.children
    local i=#list+1
    while i>1 and list[i-1].z>child.z do i=i-1 end
    table.insert(list,i,child)
end
function node:removeChild(child)
    for i,v in ipairs(self.children) do
        if v==child then table.remove(self.children,i) child.parent=nil return end
    end
end
function node:removeChildByTag(tag)
    for _,c in ipairs(self.children) do if c.tag==tag then self:removeChild(c) return end end
end
function node:setTexture(path)
    self.image,self.w,self.h=texture(find(path))
end
function node:setString(s)
    self.text=tostring(s)
    self.w,self.h=(utf8.len(self.text) or #self.text)*self.size,self.size
end
function node:registerScriptTapHandler(fn) self.tap=fn end
function node:addTouchEventListener(fn) self.button=fn end
function node:getEventDispatcher() return director end
function director:addEventListenerWithSceneGraphPriority(handler,target)
    table.insert(target.listeners,handler)
end
cc.Handler={EVENT_TOUCH_BEGAN=1,EVENT_TOUCH_MOVED=2,EVENT_TOUCH_ENDED=3,EVENT_TOUCH_CANCELLED=4}
cc.EventListenerTouchOneByOne={create=function()
    return {setSwallowTouches=function(l,v) l.swallow=v end,
            registerScriptHandler=function(l,fn,kind) l[kind]=fn end}
end}
cc.Node={create=function()return new("node")end}
cc.Layer={create=function()return new("layer")end}
cc.LayerColor={create=function(_,color,w,h)
    local o=new("layer")
    o.color,o.w,o.h=color,w or win.width,h or win.height
    return o
end}
cc.Scene={create=function()return new("scene")end}
cc.Sprite={create=function(_,path)
    local o=new("sprite")
    if path then o:setTexture(path) end
    return o
end}
ccui.Button={create=function(_,path,pressed)
    local o=cc.Sprite:create(path)
    o.kind,o.normal,o.pressed="button",path,pressed
    return o
end}
cc.Label={createWithSystemFont=function(_,s,font,size)
    local o=new("text")
    o.font,o.size=font,size
    o:setString(s)
    return o
end}
cc.Menu={create=function(_,...)
    local o=new("menu")
    o:setPosition(win.width*.5,win.height*.5)
    for _,child in ipairs({...}) do o:addChild(child) end
    return o
end}
cc.MenuItemFont={size=20,font="Arial"}
function cc.MenuItemFont:setFontName(s) self.font=s end
function cc.MenuItemFont:setFontSize(n) self.size=n end
function cc.MenuItemFont:create(s)return cc.Label:createWithSystemFont(s,self.font,self.size) end
cc.MenuItemImage={create=function(_,path,pressed)return ccui.Button:create(path,pressed)end}
local function class(name,base)
    local t={__cname=name}
    local parent=type(base)=="table" and base or nil
    setmetatable(t,{__index=parent or node})
    t.__index=t
    function t.new(...)
        local obj
        if type(base)=="function" then obj=base(...)
        elseif parent then obj=parent.new(...)
        else obj={} end
        setmetatable(obj,t)
        if obj.ctor then obj:ctor(...) end
        return obj
    end
    return t
end

-- Actions return unused frame time, so short actions chained in a sequence
-- cannot gain an extra frame at every boundary.
local function tween(duration,start,apply)
    return function(n)
        local time=0
        local a,b=start(n)
        return function(dt)
            time=time+dt
            apply(n,duration<=0 and 1 or math.min(time/duration,1),a,b)
            if time+1e-8>=duration then return math.max(0,time-duration) end
        end
    end
end
cc.MoveTo={create=function(_,time,p)
    return tween(time,node.getPosition,function(n,f,x,y)n:setPosition(x+(p.x-x)*f,y+(p.y-y)*f) end)
end}
cc.RotateTo={create=function(_,time,angle)
    return tween(time,function(n)return n.angle end,function(n,f,a)n.angle=a+((angle-a+180)%360-180)*f end)
end}
cc.CallFunc={create=function(_,fn) return function(n)return function(dt)fn(n) return dt end end end}
cc.Sequence={create=function(_,...)
    local actions={...}
    return function(n)
        local i,run=1,nil
        return function(dt)
            while actions[i] do
                run=run or actions[i](n)
                dt=run(dt)
                if not dt then return end
                run,i=nil,i+1
            end
            return dt
        end
    end
end}
cc.RepeatForever={create=function(_,action)
    return function(n)
        local run=action(n)
        return function(dt)
            local left=run(dt)
            if left then run=action(n) if left>0 then run(left) end end
        end
    end
end}
local animation={}
function animation:addSpriteFrameWithFile(path) self.frames[#self.frames+1]=path end
function animation:setDelayPerUnit(d) self.delay=d end
function animation:setRestoreOriginalFrame(b) self.restore=b end
function animation:setLoops(n) self.loops=n end
cc.Animation={create=function()
    return setmetatable({frames={},delay=1,loops=1},{__index=animation})
end}
cc.Animate={create=function(_,a)
    return function(n)
        local time,original,w,h=0,n.image,n.w,n.h
        local total=#a.frames*a.loops*a.delay
        return function(dt)
            time=time+dt
            if time>=total then
                if a.restore then n.image,n.w,n.h=original,w,h else n:setTexture(a.frames[#a.frames]) end
                return time-total
            end
            n:setTexture(a.frames[math.floor(time/a.delay)%#a.frames+1])
        end
    end
end}
function node:runAction(action) self.actions[#self.actions+1]=action(self) end
local function update(n,dt)
    local i=1
    while n.actions[i] do
        if n.actions[i](dt) then table.remove(n.actions,i) else i=i+1 end
    end
    for _,child in ipairs(n.children) do update(child,dt) end
end
function advance(dt)
    if ended then return end
    update(scene,dt)
    local order={}
    for id in pairs(jobs) do order[#order+1]=id end
    table.sort(order)
    for _,id in ipairs(order) do
        local j=jobs[id]
        if j and not j.paused then
            j.time=j.time+dt
            if j.time+1e-8>=j.period then
                local elapsed=j.time
                j.time=j.period>0 and math.max(0,j.time-j.period) or 0
                j.fn(elapsed)
            end
        end
    end
end

local interactive,claims={},{}
local function visit(n,x,y,sx,sy,angle,depth)
    if not n.visible then return end
    assert(depth<64,"scene tree limit")
    local c,s=math.cos(angle),math.sin(angle)
    local px=x+n.px*sx*c+n.py*sy*s
    local py=y+n.py*sy*c-n.px*sx*s
    angle=angle+math.rad(n.angle)
    c,s=math.cos(angle),math.sin(angle)
    sx,sy=sx*n.sx,sy*n.sy
    local w,h=n.w*sx,n.h*sy
    x,y=px-n.ax*w*c-n.ay*h*s,py-n.ay*h*c+n.ax*w*s
    local i=1
    while n.children[i] and n.children[i].z<0 do
        visit(n.children[i],x,y,sx,sy,angle,depth+1)
        i=i+1
    end
    local cx,cy=x+(w*c+h*s)*.5,y+(h*c-w*s)*.5
    if n.image then paint(n.image,cx,cy,sx,sy,angle)
    elseif n.color then fill_rect(n.color,cx,cy,w,h)
    elseif n.text then caption(n.text,cx,cy,n.size*sy,w) end
    if n.tap or n.button or #n.listeners>0 then
        interactive[#interactive+1]={n=n,rect={x=x,y=y,width=w,height=h}}
    end
    while n.children[i] do
        visit(n.children[i],x,y,sx,sy,angle,depth+1)
        i=i+1
    end
end
function render()
    background(ended)
    interactive={}
    visit(scene,0,0,1,1,0,0)
end
function touch_event(kind,x,y)
    if ended then return end
    local p=cc.p(x,y)
    local touch={getLocation=function() return p end}
    if kind==1 then
        claims={}
        for i=#interactive,1,-1 do
            local hit=interactive[i]
            local n=hit.n
            if (n.button or n.tap) and cc.rectContainsPoint(hit.rect,p) then
                if n.pressed then n:setTexture(n.pressed) end
                claims[#claims+1]=hit
                if n.button then n.button(n,0) end
                return
            end
            for _,l in ipairs(n.listeners) do
                if l[1] and l[1](touch,{}) then
                    claims[#claims+1]={handler=l}
                    if l.swallow then return end
                end
            end
        end
    else
        for _,hit in ipairs(claims) do
            if hit.handler then
                local fn=hit.handler[kind]
                if fn then fn(touch,{}) end
            else
                local n=hit.n
                if n.pressed and kind~=2 then n:setTexture(n.normal) end
                local inside=cc.rectContainsPoint(hit.rect,p)
                if n.tap and kind==3 and inside then n.tap(n.tag,n) end
                if n.button then n.button(n,kind==2 and 1 or (kind==3 and inside and 2 or 3)) end
            end
        end
        if kind~=2 then claims={} end
    end
end

local loaded={Cocos2d=cc,Cocos2dConstants=cc,math=math,string=string,table=table}
local env={cc=cc,ccui=ccui,class=class,package={loaded=loaded},math=math,table=table,
    string=string,utf8=utf8,os={time=now},assert=assert,error=error,print=function()end,
    next=next,unpack=table.unpack,ipairs=ipairs,pairs=pairs,type=type,tostring=tostring,
    tonumber=tonumber,select=select,debug={traceback=traceback},
    collectgarbage=gc,showAds=ads,hideAds=ads}
env._G=env
-- Game code may handle ordinary script errors, but cannot consume a budget interrupt.
local function checked(...)
    check_budget()
    return ...
end
env.xpcall=function(...) return checked(xpcall(...)) end
env.pcall=function(...) return checked(pcall(...)) end
local function run(path)
    local f,err=load(source(path),"@"..path,"t",env)
    assert(f,err)
    return f()
end
function env.require(name)
    assert(name:match("^[%w_%./]+$") and not name:find("..",1,true),"invalid module")
    if not loaded[name] then
        loaded[name]=true
        loaded[name]=run(find(name:gsub("%.","/")..".lua")) or true
    end
    return loaded[name]
end
viewport(win.width,win.height)
run("src/main.lua")
assert(scene and not ended,"no active scene")
render()
)cc"
