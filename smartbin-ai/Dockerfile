# CPU image of the SmartBin AI service (plan B: the camera board posts a JPEG to /predict).
FROM python:3.12-slim
ENV PYTHONDONTWRITEBYTECODE=1 PYTHONUNBUFFERED=1 PIP_NO_CACHE_DIR=1
WORKDIR /app
COPY requirements.txt ./
RUN pip install torch==2.10.0 torchvision==0.25.0 --index-url https://download.pytorch.org/whl/cpu \
    && pip install -r requirements.txt \
    && pip check
COPY smartbin ./smartbin
COPY models/best.pt models/manifest.json ./models/
RUN useradd --system --no-create-home smartbin
USER smartbin
EXPOSE 8000
HEALTHCHECK --interval=15s --timeout=5s --start-period=30s --retries=3 \
    CMD python -c "import urllib.request; urllib.request.urlopen('http://127.0.0.1:8000/health', timeout=3)"
# The bundled checkpoint is verified against models/manifest.json at start-up.
CMD ["python", "-m", "uvicorn", "smartbin.service:app_from_env", "--factory", "--host", "0.0.0.0", "--port", "8000"]
