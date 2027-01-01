from fastapi import FastAPI, Path
from fastapi.responses import JSONResponse
from fastapi.exceptions import RequestValidationError

app = FastAPI()
items = [{"id":1,"name":"茶","price":18},{"id":2,"name":"咖啡","price":25}]

@app.get("/health")
async def health():
    return True

@app.get("/items")
async def listing():
    return items

@app.get("/items/{id}")
async def item(id: int = Path(ge=1)):
    if id <= len(items):
        return items[id-1]
    return JSONResponse({"detail":"商品不存在"}, status_code=404)

@app.exception_handler(RequestValidationError)
async def invalid(request, exc):
    return JSONResponse({"detail":"id 需要正整数"}, status_code=422)
