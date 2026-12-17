FROM python:3.12-alpine
WORKDIR /app
COPY serve.py /app/serve.py
COPY ui /app/ui
ENV COMMAND_CENTER_HOST=0.0.0.0 \
    COMMAND_CENTER_PORT=7890 \
    COMMAND_CENTER_STATE_DIR=/data
VOLUME ["/data"]
EXPOSE 7890
CMD ["python3", "/app/serve.py"]
