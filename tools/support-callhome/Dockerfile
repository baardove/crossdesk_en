FROM python:3.12-slim

WORKDIR /app
RUN pip install --no-cache-dir websockets==16.0
COPY server.py support_ai.py support_triage.py panel.html /app/

ENV SUPPORT_HOST=127.0.0.1 \
    SUPPORT_PORT=9100 \
    SUPPORT_TTL_SECONDS=35

EXPOSE 9100

USER 65534:65534
CMD ["python3", "/app/server.py"]
